"""Builds the engine's interface textures: the remastered interface's from the design, and the launcher's logo.

python build.py [--out DIR] [--archive FILE] [--jobs N] [screen ...]
python build.py --check       (exit 0 when Pillow, NumPy and Chrome are there)
python build.py --versions    (what decides the pictures besides the files)

Without DIR the files go to tmp/ui-textures in the repository, without a screen every map is made, and without N as many
programs run at once as this computer has threads.

DIR gets textures/ui/remaster/<faction>/..., textures/ui/launcher/logo_<size>.dds and vec/scfa-vec.bin (the vector
pictures the GPU draws, tools/ui-vec/vecpack.py, from the launcher's icon table). With --archive, they are also
packed into FILE, scfa-ui.nx2, which the build puts next to the executable and the engine mounts at /scfa
(cmake/ScfaUiTextures.cmake). Nothing made here is kept in the repository.

For each faction the design is drawn as whole-screen layers (render.py: every button in one state, faces without
icons, icons alone, bars empty or full) at twice the design's size. Each texture of the map (maps/<screen>.json)
covers a rectangle of the screen; where rectangles overlap, the smaller one takes the pixels, so the game, which draws
them all, shows each pixel once. A texture's picture is its rectangle cut from its state's layer, scaled to the size
of the game's own file, and written as a 32-bit DDS (dds.py): exact, as the thin light tubes need.
"""
import glob
import io
import json
import os
import re
import shutil
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, '..', '..'))


def check():
    """Ends with one line for CMake's message when something is missing or older than its RELEASE.

    An older Python has to get through this function, and nothing else is imported before it.
    """
    with open(os.path.join(REPO, 'cmake', 'settings', 'tools.cmake'), encoding='utf-8') as file:
        oldest = dict(re.findall(r'^scfa_tool\(ALL (\w+) RELEASE ([0-9.]+)', file.read(), re.MULTILINE))

    def look(name, tool, version):
        numbers = [tuple(map(int, re.findall(r'\d+', text)[:3])) for text in (version, oldest[tool])]
        if numbers[0] < numbers[1]:
            sys.exit('%s %s or newer is missing, this is %s' % (name, oldest[tool], version))

    look('Python', 'python', '%d.%d.%d' % sys.version_info[:3])
    for name, module, tool in (('NumPy', 'numpy', 'numpy'), ('Pillow', 'PIL', 'pillow')):
        try:
            version = __import__(module).__version__
        except ImportError:
            sys.exit('%s is missing' % name)
        look(name, tool, version)


if sys.argv[1:2] == ['--check']:
    check()

import numpy as np  # noqa: E402 # not before the check above
import PIL  # noqa: E402
from PIL import Image  # noqa: E402

sys.path.insert(0, HERE)
import dds  # noqa: E402
import render  # noqa: E402

LOGO_SIZES = (32, 64, 128)  # the launcher draws the logo 28 to 52 units wide at UI scales up to 2 (Theme.Emblem)
FACTIONS = ['uef', 'cybran', 'aeon', 'seraphim']
SCALE = 2  # device pixels per design pixel

# Bars: the game draws a back and a fill over it. Backs are cut from the layer with the design's bars empty, fills
# from the layer with them full, both from the back's rectangle (a fill's own control can be wider than the bar).
FILL = {
    '/game/resource-bars/mini-mass-bar_bmp.dds': '/game/resource-mini-bars/mini-energy-bar-back_bmp.dds',
    '/game/resource-bars/mini-energy-bar_bmp.dds': '/game/resource-mini-bars/mini-energy-bar-back_bmp.dds',
    '/game/unit-build-over-panel/healthbar_green.dds': '/game/unit-build-over-panel/healthbar_bg.dds',
    '/game/avatar/health-bar-green.dds': '/game/avatar/health-bar-back_bmp.dds',
}


# Textures the game stretches across a long stretch of panel, cut from a plain part of it instead of their own place
# (where the design has a button or a slot): [x, y, w, h] in design pixels.
SOURCE = {
    '/game/construct-panel/que-panel_bmp_m.dds': [1700, 941, 7, 62],
}


def layer_key(state, part, bars=0):
    sel = state.startswith('sel')
    base = state[3:] if sel else state
    return (base or 'up', sel, part, bars)


def is_control(entry):
    """A button or other control, cut without the panel behind it where the design draws it as a button: the panel's
    glass under it is the vector frame's, so a cut copy of it would show its edge at other UI scales."""
    return entry['part'] == 'all' and entry['file'] not in FILL and entry['file'] not in SOURCE and not is_frame(entry)


def layers_for(entries):
    keys = set()
    for e in entries:
        for state in e['states'].values():
            keys.add(layer_key(state, e['part'], 1 if e['file'] in FILL else 0))
            if is_control(e):
                keys.add(layer_key(state, 'btn'))
    return sorted(keys)


def pixels_of(png):
    """The rows of RGBA of a picture that was asked for, when it is drawn."""
    return np.asarray(Image.open(io.BytesIO(png.result())).convert('RGBA'))


def ask_layers(painter, faction, screen, keys):
    """Asks for every layer of `keys`, drawn a few to a page: [(the page's keys, its picture)]."""
    out = []
    per_page = 3
    for i in range(0, len(keys), per_page):
        group = keys[i:i + per_page]
        cells = []
        for j, (state, sel, part, bars) in enumerate(group):
            cells.append({'x': 0, 'y': j * 1080, 'scale': 1, 'state': state, 'sel': sel, 'part': part,
                          'bars': bars})
        out.append((group, painter.picture(faction, screen, cells, (1920, 1080 * len(group)))))
    return out


def layers_of(asked):
    """The layers that ask_layers() asked for, as RGBA arrays of 2160 x 3840."""
    out = {}
    for group, png in asked:
        arr = pixels_of(png)
        for j, key in enumerate(group):
            out[key] = arr[j * 1080 * SCALE:(j + 1) * 1080 * SCALE]
    return out


def scaled(rect):
    x, y, w, h = rect
    return [max(0, x * SCALE), max(0, y * SCALE), (x + w) * SCALE, (y + h) * SCALE]


# Panel plates, brackets and frame pieces: under the buttons they hold, so a button keeps its pixels where one of
# these overlaps it, even a smaller one (the tab frame's corners took half of the menu and pause buttons).
FRAME_FOLDERS = ('resource-panel', 'filter-ping-panel', 'filter-ping-list-panel', 'options-panel', 'score-panel',
                 'unit-build-over-panel', 'orders-panel', 'construct-panel', 'c-q-e-panel', 'mini-map-brd',
                 'mini-map-glow-brd', 'bracket-left', 'bracket-right', 'bracket-left-energy', 'bracket-right-energy')


def is_frame(entry):
    return entry['file'].split('/')[2] in FRAME_FOLDERS if entry['file'].count('/') >= 3 else False


def ownership(entries):
    """For each design pixel (at SCALE) the index of the placement that owns it, or -1: controls first, smaller
    before larger as the map lists them, then the frame pieces in what is left."""
    owner = np.full((1080 * SCALE, 1920 * SCALE), -1, dtype=np.int32)
    for frames in (False, True):
        for i, e in enumerate(entries):
            if e['part'] == 'icon' or e['file'] in FILL or is_frame(e) != frames:
                continue
            x0, y0, x1, y1 = scaled(e['rect'])
            region = owner[y0:y1, x0:x1]
            region[region < 0] = i
    return owner


def cut(layer, rect, mask=None):
    x0, y0, x1, y1 = scaled(rect)
    pixels = layer[y0:y1, x0:x1].copy()
    # a rectangle partly off screen: pad it with transparent pixels where the screen ends
    want_w, want_h = rect[2] * SCALE, rect[3] * SCALE
    if pixels.shape[0] != want_h or pixels.shape[1] != want_w:
        full = np.zeros((want_h, want_w, 4), dtype=np.uint8)
        ox = 0 if rect[0] >= 0 else -rect[0] * SCALE
        oy = 0 if rect[1] >= 0 else -rect[1] * SCALE
        full[oy:oy + pixels.shape[0], ox:ox + pixels.shape[1]] = pixels[:want_h - oy, :want_w - ox]
        pixels = full
        if mask is not None:
            m = np.zeros((want_h, want_w), dtype=bool)
            m[oy:oy + mask.shape[0], ox:ox + mask.shape[1]] = mask[:want_h - oy, :want_w - ox]
            mask = m
    if mask is not None:
        pixels[~mask] = 0
    return pixels


def build(screen, out, painter):
    """In two steps, as build_frames(): up to `yield` it asks for its pictures, after it cuts them."""
    import extract

    m = json.load(open(os.path.join(HERE, 'maps', screen + '.json'), encoding='utf-8'))
    entries = m['entries']
    keys = layers_for(entries)
    asked = {faction: ask_layers(painter, faction, screen, keys) for faction in FACTIONS}
    # each control also as the design's own drawing, which the engine draws at the control's size on the screen
    drawings = extract.ask(painter, screen, entries, is_control)
    yield
    owner = ownership(entries)

    def back_rect(fill):
        # the back of the same bar: the placement of the back's file nearest the fill
        backs = [e['rect'] for e in entries if e['file'] == FILL[fill['file']]]
        cy = fill['rect'][1] + fill['rect'][3] / 2
        return min(backs, key=lambda r: abs(r[1] + r[3] / 2 - cy)) if backs else fill['rect']
    written = 0
    for faction in FACTIONS:
        layers = layers_of(asked.pop(faction))
        up = layers[layer_key('up', 'all')]
        # the placement each texture is cut from: the one that shows most of it
        best = {}
        for i, e in enumerate(entries):
            x0, y0, x1, y1 = scaled(e['rect'])
            mine = owner[y0:y1, x0:x1] == i
            shown = float(up[y0:y1, x0:x1, 3][mine].sum()) if e['part'] != 'icon' else 1.0
            if e['file'] in FILL:
                shown = 1.0
            if e['file'] not in best or shown > best[e['file']][0]:
                best[e['file']] = (shown, i)
        for _, i in best.values():
            e = entries[i]
            x0, y0, x1, y1 = scaled(e['rect'])
            mask = None
            rect = e['rect']
            if e['file'] in FILL:
                rect = back_rect(e)
            elif e['file'] in SOURCE:
                rect = SOURCE[e['file']]
            elif e['part'] != 'icon':
                mask = owner[y0:y1, x0:x1] == i
            part = e['part']
            if is_control(e):
                # only the button, when the design draws one there; anything else keeps what is behind it
                alone = float(cut(layers[layer_key('up', 'btn')], rect, mask)[..., 3].sum())
                whole = float(cut(up, rect, mask)[..., 3].sum())
                if whole > 0 and alone >= 0.25 * whole:
                    part = 'btn'
            for spec, state in e['states'].items():
                layer = layers[layer_key(state, part, 1 if e['file'] in FILL else 0)]
                pixels = cut(layer, rect, mask)
                # the skin's own size where its original differs (the layout sizes controls by their textures)
                size = e.get('sizes', {}).get(spec, {}).get(faction) or e['size']
                img = dds.premultiplied_resize(Image.fromarray(pixels, 'RGBA'), tuple(size))
                path = os.path.join(out, 'textures', 'ui', 'remaster', faction, spec.lstrip('/').replace('/', os.sep))
                os.makedirs(os.path.dirname(path), exist_ok=True)
                dds.write(img, path)
                written += 1
        del layers, up  # half a gigabyte, before the next faction's
    print(screen, written, 'textures')
    extract.write(out, screen, drawings)


STRIP = 4  # design pixels across a stretched part's strip: the game drew a 2 x 2 texture stretched far too faint
GUTTER = 2  # texels of neighbouring picture around each frame piece


def crop(arr, v0, v1, u0, u1):
    """arr[v0:v1, u0:u1], transparent where it reaches past the picture's edge."""
    out = np.zeros((v1 - v0, u1 - u0, arr.shape[2]), arr.dtype)
    a, b, c, d = max(v0, 0), min(v1, arr.shape[0]), max(u0, 0), min(u1, arr.shape[1])
    out[a - v0:b - v0, c - u0:d - u0] = arr[a:b, c:d]
    return out


def segments(spec, total):
    """(start, length, stretched) along one side of a padded frame: fixed lengths as given, and the stretched parts
    sharing what is left equally."""
    fixed = sum(v for v in spec if v != 's')
    stretched = sum(1 for v in spec if v == 's')
    each = (total - fixed) / stretched if stretched else 0
    if stretched and each < STRIP:
        raise ValueError('frame sample too small for its fixed parts')
    out, at = [], 0.0
    for v in spec:
        length = each if v == 's' else v
        out.append((at, length, v == 's'))
        at += length
    return out


def build_frames(out, painter):
    """Panels drawn at any size (maps/frames.json): each frame is drawn once at a sample size per faction and cut into
    textures/ui/remaster/<faction>/frames/<name>_<row><column>.dds. A fixed part keeps its pixels; a stretched part is a
    strip STRIP design pixels across, taken from its middle, which the game stretches. The cuts go to the Lua side as
    modules/lua/ui/remaster/framespec.lua (frame.lua)."""
    spec = json.load(open(os.path.join(HERE, 'maps', 'frames.json'), encoding='utf-8'))
    names = sorted(k for k in spec if not k.startswith('_'))
    # shelves on as many screens as they need
    pages, place, x, y, row = [[]], {}, 0, 0, 0
    for name in names:
        f = spec[name]
        cw, ch = f['w'] + 2 * f['pad'], f['h'] + 2 * f['pad']
        if x + cw > 1920:
            x, y, row = 0, y + row, 0
        if y + ch > 1080:
            pages.append([])
            x, y, row = 0, 0, 0
        place[name] = (x, y)
        pages[-1].append(name)
        x += cw + 4
        row = max(row, ch + 4)
    cells = [{'x': 0, 'y': 0, 'scale': 1, 'state': 'up', 'part': 'all'}]
    asked = {}
    for faction in FACTIONS:
        for i, page in enumerate(pages):
            frames = [{'js': spec[n]['js'], 'x': place[n][0] + spec[n]['pad'], 'y': place[n][1] + spec[n]['pad'],
                       'w': spec[n]['w'], 'h': spec[n]['h']} for n in page]
            asked[faction, i] = painter.picture(faction, 'frames', cells, (1920, 1080), frames)
    yield
    written, sizes = 0, {}
    for faction in FACTIONS:
        for i, page in enumerate(pages):
            arr = pixels_of(asked.pop((faction, i)))
            for name in page:
                f = spec[name]
                px, py = place[name]
                cw, ch = f['w'] + 2 * f['pad'], f['h'] + 2 * f['pad']
                for r, (y0, yl, ys) in enumerate(segments(f['y'], ch)):
                    for c, (x0, xl, xs) in enumerate(segments(f['x'], cw)):
                        a0, a1 = (x0 + xl / 2 - STRIP / 2, x0 + xl / 2 + STRIP / 2) if xs else (x0, x0 + xl)
                        b0, b1 = (y0 + yl / 2 - STRIP / 2, y0 + yl / 2 + STRIP / 2) if ys else (y0, y0 + yl)
                        # GUTTER texels of the real neighbours around each piece: the game draws only the inside
                        # (frame.lua's SetUV), so filtering at a piece's edge reads its neighbour, not padding or the
                        # far edge, which left dark seams at UI scales other than 1.25
                        u0, u1 = int(round((px + a0) * SCALE)), int(round((px + a1) * SCALE))
                        v0, v1 = int(round((py + b0) * SCALE)), int(round((py + b1) * SCALE))
                        sizes.setdefault(name, ({}, {}))
                        sizes[name][0][c] = u1 - u0 + 2 * GUTTER
                        sizes[name][1][r] = v1 - v0 + 2 * GUTTER
                        pixels = crop(arr, v0 - GUTTER, v1 + GUTTER, u0 - GUTTER, u1 + GUTTER)
                        path = os.path.join(out, 'textures', 'ui', 'remaster', faction, 'frames',
                                            '%s_%d%d.dds' % (name, r, c))
                        os.makedirs(os.path.dirname(path), exist_ok=True)
                        dds.write(Image.fromarray(pixels, 'RGBA'), path)
                        written += 1
    lua = ['-- Made by tools/ui-textures/build.py from maps/frames.json: how each frame is cut (frame.lua).',
           '-- pad: design pixels around the panel; x, y: fixed lengths in design pixels, or "s" for a stretched part;',
           '-- g: texels of neighbouring picture around each piece; tx, ty: the pieces\' texture widths and heights.',
           'Frames = {']
    for name in names:
        f = spec[name]
        side = lambda v: '{ ' + ', '.join("'s'" if p == 's' else '%g' % p for p in v) + ' }'
        nums = lambda d: '{ ' + ', '.join('%d' % d[i] for i in sorted(d)) + ' }'
        lua.append("    %s = { pad = %g, x = %s, y = %s, g = %d, tx = %s, ty = %s }," % (
            name, f['pad'], side(f['x']), side(f['y']), GUTTER, nums(sizes[name][0]), nums(sizes[name][1])))
    lua.append('}')
    path = os.path.join(out, 'modules', 'lua', 'ui', 'remaster', 'framespec.lua')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write('\n'.join(lua) + '\n')
    print('frames', written, 'textures')


def build_logo(out):
    """The project's logo (docs/images/logo.png) at the sizes the launcher picks from."""
    source = Image.open(os.path.join(REPO, 'docs', 'images', 'logo.png')).convert('RGBA')
    folder = os.path.join(out, 'textures', 'ui', 'launcher')
    os.makedirs(folder, exist_ok=True)
    for size in LOGO_SIZES:
        dds.write(dds.premultiplied_resize(source, (size, size)), os.path.join(folder, 'logo_%d.dds' % size), mips=True)
    print('logo', len(LOGO_SIZES), 'textures')


def pack(out, archive):
    """Every file under `out` into a zip the engine reads: sizes in each entry's header (no data descriptors), sorted
    names and one fixed time, so the same textures give the same archive. It gets its name when it is whole."""
    names = sorted(os.path.relpath(p, out).replace(os.sep, '/')
                   for p in glob.glob(os.path.join(out, '**', '*'), recursive=True) if os.path.isfile(p))
    os.makedirs(os.path.dirname(os.path.abspath(archive)), exist_ok=True)
    with zipfile.ZipFile(archive + '.new', 'w', zipfile.ZIP_DEFLATED) as z:
        for name in names:
            info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            with open(os.path.join(out, name), 'rb') as f:
                z.writestr(info, f.read())
    os.replace(archive + '.new', archive)
    print(archive, len(names), 'files')


def build_vec(out):
    """The vector pictures' pack (Bitmap:SetPicture): the launcher's icons, compiled from their Lua table, and the
    design's drawings written under svg/ (named svg/<faction>/..., as in the archive)."""
    sys.path.insert(0, os.path.join(REPO, 'tools', 'ui-vec'))
    import vecpack
    os.makedirs(os.path.join(out, 'vec'), exist_ok=True)
    icons = os.path.join(REPO, 'data', 'scfa', 'modules', 'lua', 'ui', 'launcher', 'icons.lua')
    argv = ['--out', os.path.join(out, 'vec', 'scfa-vec.bin'), '--lua-icons', icons]
    if os.path.isdir(os.path.join(out, 'svg')):
        argv += ['--svg-dir', os.path.join(out, 'svg') + '=svg/']
    if vecpack.main(argv) != 0:
        sys.exit('the vector pictures could not be compiled')


def versions():
    """What decides the pictures besides the files, one to a line."""
    import platform
    import zlib

    program = render.chrome()
    yield render.version(program)
    # A script that starts a Chrome with options of its own tells the version of that Chrome.
    yield ascii(os.path.realpath(program))
    yield 'Python %s for %s' % (sys.version, platform.machine())
    yield 'NumPy ' + np.__version__
    yield 'Pillow ' + PIL.__version__
    yield 'zlib ' + zlib.ZLIB_RUNTIME_VERSION


if __name__ == '__main__':
    args = sys.argv[1:]
    if args[:1] == ['--check']:
        render.chrome()
        sys.exit(0)
    if args[:1] == ['--versions']:
        print('\n'.join(versions()))
        sys.exit(0)
    out = os.path.join(REPO, 'tmp', 'ui-textures')
    archive = None
    fonts = []
    jobs = None
    while args[:1] in (['--out'], ['--archive'], ['--font'], ['--jobs']):
        if args[0] == '--out':
            out = os.path.abspath(args[1])
        elif args[0] == '--font':
            fonts.append(os.path.abspath(args[1]))
        elif args[0] == '--jobs':
            jobs = int(args[1])
        else:
            archive = os.path.abspath(args[1])
        args = args[2:]
    # fonts the interface uses, with their licence files, into fonts/ (the engine loads /scfa/fonts/*.ttf)
    for font in fonts:
        os.makedirs(os.path.join(out, 'fonts'), exist_ok=True)
        shutil.copyfile(font, os.path.join(out, 'fonts', os.path.basename(font)))
    screens = args or sorted(os.path.splitext(os.path.basename(p))[0]
                             for p in glob.glob(os.path.join(HERE, 'maps', '*.json')))
    if not args:
        build_logo(out)
    with render.Painter(SCALE, jobs) as painter:
        steps = [build_frames(out, painter) if s == 'frames' else build(s, out, painter) for s in screens]
        for step in steps:
            next(step)
        painter.finish()
        for step in steps:
            next(step, None)
    if not args:
        build_vec(out)  # after the screens: it packs the drawings they wrote under svg/
    if archive:
        pack(out, archive)

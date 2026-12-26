#!/usr/bin/env python3
"""The graphics features a player can turn on and off, read from the source: every row this engine adds to
Options > Video, with its choices, default, console variable, the renderers that have it and what each Graphics
preset sets it to.

    graphics.py render [--check]    docs/reference/data/graphics.json and docs/reference/graphics.md
    graphics.py check               rows the page could not describe

Read from:
  * the render feature registry: each `Feature feature; feature.key = ...; RegisterFeature(feature);` block in src/;
  * the option blocks of data/scfa/lua/options/options.lua (rows built in Lua);
  * the groups of Options > Video in data/scfa/lua/options/optionslogic.lua;
  * the help of each row in data/scfa/modules/lua/ui/launcher/optionhelp.lua (English);
  * the presets' table in src/moho/render/VisualPreset.cpp.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys

import lua_api

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
REFERENCE = os.path.join(ROOT, "docs", "reference")
DATA = os.path.join(REFERENCE, "data", "graphics.json")
PAGE = os.path.join(REFERENCE, "graphics.md")
DOCUMENTS = "graphics"
OPTIONS = "data/scfa/lua/options/options.lua"
LOGIC = "data/scfa/lua/options/optionslogic.lua"
HELP = "data/scfa/modules/lua/ui/launcher/optionhelp.lua"
PRESETS = "src/moho/render/VisualPreset.cpp"
MADE = "<!-- Made by tools/docs/graphics.py from the source: run its `render`, don't edit. -->"

# The presets as Options > Video names them, by the key the source uses.
PRESET_NAMES = (("original", "Low"), ("balanced", "Medium"), ("enhanced", "High"), ("high", "Ultra"))
RENDERERS = (("D3D9", "Direct3D 9"), ("D3D11", "Direct3D 11"), ("D3D12", "Direct3D 12"), ("Vulkan", "Vulkan"))
# The rows before the groups: where the game draws, and the preset.
SCREEN = ("scfa_visual_preset", "graphics_api", "graphics_adapter", "display_monitor", "fps_limit", "render_scale")
SCREEN += ("render_scale_fps",)
C_STRING = r'"(?:[^"\\\n]|\\.)*"'
LUA_STRING = r"'(?:[^'\\\n]|\\.)*'|\"(?:[^\"\\\n]|\\.)*\""


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8", errors="replace") as handle:
        return handle.read()


def loc(text):
    """A row's or a state's text without its translation tag: `<LOC _Off>` is Off, `<LOC key>Text` is Text."""
    match = re.match(r"<LOC ([^>]*)>(.*)$", text, re.DOTALL)
    if not match:
        return text
    return match.group(2) or match.group(1).lstrip("_").replace("_", " ")


def statement(text, at):
    """The text from `at` to the `;` that ends the statement, strings and brackets skipped."""
    depth, index = 0, at
    while index < len(text):
        char = text[index]
        if char == '"':
            index = lua_api.skip_string(text, index)
            continue
        if char in "({[":
            depth += 1
        elif char in ")}]":
            depth -= 1
        elif char == ";" and depth <= 0:
            break
        index += 1
    return text[at:index]


def support_arguments(text):
    """The renderers a file's SupportOn helper takes as its yes/no arguments, in order."""
    match = re.search(r"void SupportOn\s*\(([^)]*)\)", text)
    if not match:
        return []
    names = re.findall(r"bool\s+(\w+)", match.group(1))
    return [next((api for api, _ in RENDERERS if api.lower() == name.lower()), name) for name in names]


def function_around(text, at):
    """(name, [parameter names]) of the function whose body holds the index `at`, or None."""
    best = None
    for match in re.finditer(r"\b(\w+)\s*\(([^()]*)\)\s*\{", text[:at]):
        if match.group(1) not in ("if", "for", "while", "switch") and lua_api.close_of(text, match.end() - 1) > at:
            best = match
    if best is None:
        return None
    names = [part.split("=")[0].split()[-1].lstrip("*&") for part in best.group(2).split(",") if part.strip()]
    return best.group(1), names


def feature_blocks(text):
    """[{field: its expression}] of every feature a source file registers, in order: one for each
    `Feature x; x.key = ...; RegisterFeature(x)`, and one for each call of a helper that fills a feature from its
    arguments."""
    blocks = []
    for match in re.finditer(r"\bFeature (\w+);(.*?)RegisterFeature\(\1\)", text, re.DOTALL):
        name, block = match.group(1), match.group(2)
        fields = {"": block}
        for field in re.finditer(r"\b%s\.(\w+)\s*=\s*" % name, block):
            fields.setdefault(field.group(1), statement(block, field.end()).strip())
        if lua_api.literal(fields.get("key", "")):
            blocks.append(fields)
            continue
        helper = function_around(text, match.start())
        if helper is None:
            continue
        for call in re.finditer(r"\b%s\(" % re.escape(helper[0]), text):
            values = dict(zip(helper[1], lua_api.arguments(text, call.end())))
            if lua_api.literal(values.get(fields.get("key", ""), "")):
                blocks.append({field: values.get(value, value) for field, value in fields.items()})
    return blocks


def registered(text, constant=None, starting=None):
    """The features one source file registers: [{key, title, tip, console, states, default, renderers, ...}].
    `constant(name)` gives the number a named constant holds, `starting(key)` the state key that StartingStateKey
    (DeviceClass.cpp) has for a strong computer."""
    helper, found = support_arguments(text), []
    for fields in feature_blocks(text):
        block = fields[""]
        made = {"key": lua_api.literal(fields["key"]), "from": "registry"}
        for name in ("title", "tip", "console"):
            value = lua_api.literal(fields.get(name, ""))
            if value:
                made[name] = loc(value)
        states = []
        for state in re.findall(r"\{\s*(%s(?:\s*,\s*%s)*)(?:\s*,\s*&\w+)?\s*\}" % (C_STRING, C_STRING), fields.get("states", "")):
            parts = [lua_api.unescape(part[1:-1]) for part in re.findall(C_STRING, state)]
            states.append({"text": loc(parts[0]), "key": parts[1] if len(parts) > 1 else str(len(states))})

        def state_key(level, states=states):
            if not level.isdigit() and constant:
                level = str(constant(level) or "")
            return states[int(level)]["key"] if level.isdigit() and int(level) < len(states) else None

        if states:
            made["states"] = states
            level = fields.get("defaultLevel", "0")
            if starting and "StartingStateKey" in block and not re.fullmatch(r"\w+", level):
                default = starting(made["key"])
            else:
                default = state_key(level)
            if default is not None:
                made["default"] = default
            others = {
                api: state_key(level) for api, level in re.findall(r"Api::(\w+)\)\]\.defaultLevel\s*=\s*(\w+)", block)
            }
            others = {api: key for api, key in others.items() if key is not None and key != made.get("default")}
            if others:
                made["defaults"] = others
        for flag, name in (("needsRestart", "restart"), ("needsRayTracing", "ray_tracing")):
            if fields.get(flag) == "true":
                made[name] = True
        if fields.get("visualPreset") == "true":
            made["preset"] = True
        renderers = set(re.findall(r"Api::(\w+)\)\]\.supported\s*=\s*true", block))
        call = re.search(r"\bSupportOn\(\w+\s*,([^;]*)\)", block)
        if call and helper:
            values = re.findall(r"\b(true|false)\b", call.group(1))
            renderers.update(api for api, value in zip(helper, values) if value == "true")
        if not renderers and re.search(r"std::begin\(\w+\.apis\)", block) and found:
            renderers = set(found[-1].get("renderers", []))  # the feature takes the support of the one before it
        if renderers:
            made["renderers"] = [api for api, _ in RENDERERS if api in renderers]
        found.append(made)
    return found


def lua_text(expression):
    """The text of Lua string literals joined with `..`, or None."""
    parts = re.findall(LUA_STRING, expression)
    if not parts or re.sub(LUA_STRING, "", expression).replace("..", "").strip():
        return None
    return "".join(lua_api.unescape(part[1:-1]) for part in parts)


def lua_table(text, at):
    """(start, end) of the Lua table that holds the index `at`, strings skipped going forward."""
    depth, start = 0, at
    while start >= 0:
        if text[start] == "}":
            depth += 1
        elif text[start] == "{":
            if depth == 0:
                break
            depth -= 1
        start -= 1
    depth, end = 0, start
    while end < len(text):
        char = text[end]
        if text.startswith("--", end):
            end = text.find("\n", end)
            if end < 0:
                return start, len(text)
            continue
        if char in "'\"":
            literal = re.compile(LUA_STRING).match(text, end)
            end = literal.end() if literal else end + 1
            continue
        if char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                break
        end += 1
    return start, end + 1


def lua_value(block, name):
    """The text after `name =` in a Lua table up to its comma or line end, for a plain value or joined strings."""
    match = re.search(r"\b%s\s*=\s*((?:%s)(?:\s*\.\.\s*(?:%s))*|[\w.-]+)" % (name, LUA_STRING, LUA_STRING), block)
    return match.group(1) if match else None


def lua_rows(text):
    """The option rows the Lua file builds: [{key, title, tip, console, states, default, presets}]."""
    found = []
    for match in re.finditer(r"\bkey\s*=\s*'(\w+)'", text):
        start, end = lua_table(text, match.start())
        block = text[start:end]
        title = lua_text(lua_value(block, "title") or "")
        if not title or not re.search(r"\b(?:type|custom)\s*=", block):
            continue  # a state of a row, not a row
        made = {"key": match.group(1), "title": loc(title), "from": "lua"}
        tip = lua_text(lua_value(block, "tip") or "")
        if tip:
            made["tip"] = loc(tip)
        states = [
            {"text": loc(lua_text(label)), "key": key.strip("'\"")}
            for label, key in re.findall(r"\{\s*text\s*=\s*(%s)\s*,\s*key\s*=\s*([^,}\s]+)" % LUA_STRING, block)
        ]
        if not states and re.search(r"\btype\s*=\s*'toggle'", block):
            states = [{"text": "On", "key": "1"}, {"text": "Off", "key": "0"}]
        if states:
            made["states"] = states
        default = lua_value(block, "default")
        if default is not None:
            made["default"] = default.strip("'\"")
        if re.search(r"\brestart\s*=\s*true", block):
            made["restart"] = True
        presets = re.search(r"\bpresetKeys\s*=\s*\{([^}]*)\}", block)
        if presets:
            made["presets"] = {
                key: value.strip("'\"") for key, value in re.findall(r"(\w+)\s*=\s*([^,\s]+)", presets.group(1))
            }
        commands = []
        for command in re.findall(r"ConExecute\(\s*'(\w+)", block):
            if command not in commands:
                commands.append(command)
        if commands:
            made["console"] = commands[0]
            made["consoles"] = commands
        found.append(made)
    return found


def groups(text):
    """[(name, title, [keys])] of Options > Video, in the order the options screen lists them."""
    titles = dict(
        re.findall(r"(\w+)\s*=\s*'([^']*)'", re.search(r"scfaGroupTitles\s*=\s*\{(.*?)\n\}", text, re.DOTALL).group(1))
    )
    listed = []
    for name, keys in re.findall(r"\{\s*name\s*=\s*'(\w+)'\s*,\s*keys\s*=\s*\{(.*?)\}\s*\}", text, re.DOTALL):
        listed.append((name, titles.get(name, name), re.findall(r"'(\w+)'", keys)))
    return titles, listed


def help_texts(text):
    """{option key: its English help} from the launcher's option help."""
    body = text[text.index("local texts = {") :]
    return {
        key: lua_api.unescape(value[1:-1])
        for key, value in re.findall(r"^    (\w+) = \{\s*\n\s*us = (%s)" % LUA_STRING, body, re.MULTILINE)
    }


def preset_choices(text):
    """{option key: {original, balanced, high}} from the presets' table."""
    table = re.search(r"kChoices\[\]\s*=\s*\{(.*?)\n    \};", text, re.DOTALL).group(1)
    return {
        key: {"original": low, "balanced": medium, "high": ultra}
        for key, low, medium, ultra in re.findall(r'\{"(\w+)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)"\}', table)
    }


def documents():
    """{path from docs/: text} of the documents a row can point to for more: the pages of the graphics folder."""
    folder = os.path.join(ROOT, "docs", DOCUMENTS)
    return {
        "%s/%s" % (DOCUMENTS, name): read("docs/%s/%s" % (DOCUMENTS, name))
        for name in sorted(os.listdir(folder))
        if name.endswith(".md")
    }


def anchor(heading):
    """The link GitHub gives a heading."""
    return re.sub(r"[^\w\- ]", "", heading.strip().lower()).replace(" ", "-")


def more_of(row, texts):
    """Where a row is described: the section whose heading is the row's title, else the document that names its key
    or console variable at least three times, the most often."""
    title = row.get("title", "").lower()
    for name, text in texts.items():
        for heading in re.findall(r"^#+ (.+)$", text, re.MULTILINE):
            words = re.sub(r"\s*\(.*$", "", heading).lower()
            if title and (words == title or words.startswith(title + ":")):
                return name if text.lstrip().startswith("# " + heading) else "%s#%s" % (name, anchor(heading))
    words = [word for word in (row["key"], *row.get("consoles", [row.get("console")])) if word]
    best, score = None, 2
    for name, text in texts.items():
        count = sum(text.count("`%s`" % word) for word in words)
        if count > score:
            best, score = name, count
    return best


def collect():
    """The data: the groups of Options > Video with every row the source describes."""
    rows, sources = {}, list(lua_api.checkout_sources(ROOT))

    def constant(name):
        for _, text in sources:
            if name in text:
                match = re.search(r"\b%s\s*=\s*(\d+)\s*;" % re.escape(name), text)
                if match:
                    return int(match.group(1))
        return None

    def starting(key):
        for _, text in sources:
            if "kStartingOptions[]" in text:
                match = re.search(r'\{"%s",\s*\{([^}]*)\}\}' % re.escape(key), text)
                if match:
                    return re.findall(C_STRING, match.group(1))[-1][1:-1]
        return None

    for path, text in sources:
        if "RegisterFeature(" in text and "Feature " in text:
            for row in registered(text, constant, starting):
                rows.setdefault(row["key"], {**row, "file": path})
    for row in lua_rows(read(OPTIONS)):
        rows.setdefault(row["key"], {**row, "file": OPTIONS})
    titles, listed = groups(read(LOGIC))
    helps, choices, texts = help_texts(read(HELP)), preset_choices(read(PRESETS)), documents()
    grouped = [("screen", titles.get("screen", "Screen and performance"), list(SCREEN)), *listed]
    made, missing = [], []
    for name, title, keys in grouped:
        items = []
        for key in keys:
            row = rows.get(key)
            if row is None:
                missing.append(key)
                continue
            row = dict(row)
            if key in helps:
                row["help"] = helps[key]
            presets = dict(row.pop("presets", {}))
            if key in choices:
                presets = {**choices[key], "enhanced": row.get("default", "")}
            if presets:
                row["presets"] = presets
            more = more_of(row, texts)
            if more:
                row["more"] = more
            items.append(row)
        made.append({"name": name, "title": title, "rows": items})
    return {
        "about": "The rows this engine adds to Options > Video, by the group the options screen lists them in. states: "
        "the choices (text, and the key the profile stores); default: the key a new profile starts with; console: the "
        "console variable the row sets; renderers: where the row exists; presets: the key each Graphics preset sets "
        "(original = Low, balanced = Medium, enhanced = High, high = Ultra). Made by tools/docs/graphics.py.",
        "groups": made,
        "game": sorted(missing),
    }


def cell(text):
    return lua_api.cell(text)


def state_text(row, key):
    """What the options screen shows for a state's key."""
    for state in row.get("states", []):
        if state["key"] == str(key):
            return state["text"]
    return str(key)


def facts(row):
    parts = []
    if row.get("states"):
        shown = [
            "**%s**" % cell(s["text"]) if s["key"] == row.get("default") else cell(s["text"]) for s in row["states"]
        ]
        parts.append("Choices: " + ", ".join(shown))
    if row.get("console"):
        parts.append("Switch: " + ", ".join("`%s`" % name for name in row.get("consoles", [row["console"]])))
    if row.get("renderers"):
        parts.append("On: " + ", ".join(dict(RENDERERS)[api] for api in row["renderers"]))
    for api, key in row.get("defaults", {}).items():
        parts.append("Starts at %s on %s" % (cell(state_text(row, key)), dict(RENDERERS).get(api, api)))
    if row.get("ray_tracing"):
        parts.append("Needs a card that traces rays")
    if row.get("restart"):
        parts.append("Needs a restart")
    if row.get("more"):
        parts.append("More: [%s](../%s)" % (row["more"].split("#")[0].split("/")[-1], row["more"]))
    return " · ".join(parts)


INTRO = (
    "What this engine adds to the picture of the 2007 game, as the %d rows it adds to Options > Video. Nearly every "
    "row turns one feature on or off or sets its level. All of it is drawing only: none changes what happens in a "
    "game, so players with different settings play together and replays stay the same."
)
NOTES = (
    (
        "- **Graphics preset** sets every row at once: Low is the picture of the original game, Ultra turns every "
        "addition on. [What each preset sets](#what-each-preset-sets) is the table at the end."
    ),
    (
        "- A row exists only on the renderers that can draw it (Direct3D 11, Direct3D 12, Vulkan; Direct3D 9 keeps "
        "the original picture with a few additions). The default in **bold** is the one a new profile starts with "
        "on a strong graphics card; the engine sorts cards into four classes and a weaker one can start lower."
    ),
    (
        "- *Switch* is the console variable behind a row, for the console or the command line. Many more switches "
        "have no row: [graphics switches by feature](switches-graphics.md)."
    ),
)
PRESET_NOTE = (
    "High is each row's own default, so a row that starts lower on one renderer (its line says so) is lower there "
    "under High too. A row that is not in the table keeps its own setting when the preset changes. The preset also "
    "sets the game's own quality rows (fidelity, shadows, texture detail, level of detail)."
)
GAME_ROWS = (
    "These rows of Options > Video are the original game's or FAF's, listed in the same groups; this engine keeps "
    "them as they are: %s."
)
FOOT = (
    "Data: [data/graphics.json](data/graphics.json). Tool: `python tools/docs/graphics.py render` after changing a "
    "row in the source."
)


def render_page(data):
    every = [row for group in data["groups"] for row in group["rows"]]
    lines = [MADE, "", "# Graphics features", "", INTRO % len(every), "", *NOTES, ""]
    for group in data["groups"]:
        if not group["rows"]:
            continue
        lines += ["## %s" % group["title"], "", "| Option | What it does |", "|---|---|"]
        for row in group["rows"]:
            text = cell(row.get("help") or row.get("tip") or "")
            small = facts(row)
            if text and small:
                text = "%s<br><sub>%s</sub>" % (text, small)
            lines.append("| %s<br>`%s` | %s |" % (cell(row["title"]), row["key"], text or small))
        lines.append("")
    lines += ["## What each preset sets", "", "| Option | Low | Medium | High | Ultra |", "|---|---|---|---|---|"]
    for row in every:
        if row.get("presets") and not row.get("preset"):
            values = [cell(state_text(row, row["presets"].get(key, ""))) for key, _ in PRESET_NAMES]
            lines.append("| %s | %s |" % (cell(row["title"]), " | ".join(values)))
    lines += ["", PRESET_NOTE, ""]
    if data["game"]:
        lines += ["## The game's own rows", "", GAME_ROWS % ", ".join("`%s`" % key for key in data["game"]), ""]
    lines += [FOOT, ""]
    return "\n".join(lines)


def pages(data):
    return {DATA: json.dumps(data, indent=1, ensure_ascii=False) + "\n", PAGE: render_page(data)}


def render(check):
    stale = []
    for path, text in pages(collect()).items():
        current = None
        if os.path.isfile(path):
            with open(path, encoding="utf-8") as handle:
                current = handle.read()
        if current == text:
            continue
        stale.append(os.path.relpath(path, ROOT).replace("\\", "/"))
        if not check:
            with open(path, "w", encoding="utf-8", newline="\n") as handle:
                handle.write(text)
    if check and stale:
        print("out of step with the source: %s; run `python tools/docs/graphics.py render`" % ", ".join(stale))
        return 1
    print("%d graphics reference files %s" % (len(stale), "to write" if check else "written"))
    return 0


def check():
    data = collect()
    for group in data["groups"]:
        for row in group["rows"]:
            lacking = [name for name in ("states", "default") if name not in row]
            if not (row.get("help") or row.get("tip")):
                lacking.append("text")
            if lacking:
                print("%s (%s): no %s" % (row["key"], row["file"], ", ".join(lacking)))
    print("%d rows, %d of the game's own" % (sum(len(group["rows"]) for group in data["groups"]), len(data["game"])))
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("render").add_argument("--check", action="store_true")
    commands.add_parser("check")
    options = parser.parse_args(argv)
    if options.command == "render":
        return render(options.check)
    return check()


if __name__ == "__main__":
    sys.exit(main())

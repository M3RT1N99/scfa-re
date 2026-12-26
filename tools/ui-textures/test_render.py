# scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
# Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
"""Tests of how the design's pages are drawn (render.py), with a program in place of Chrome that draws nothing: the
picture of a page is its address. Nothing is written to the disk: what render.py keeps in files is in memory here.

    python -m unittest discover -s tools/ui-textures
"""

import io
import itertools
import os
import pathlib
import re
import runpy
import sys
import tempfile
import threading
import types
import unittest
from unittest import mock

import render

PIPE = unittest.skipUnless(hasattr(os, 'posix_spawn'), 'Python gives no program descriptors 3 and 4 here')

# The name of the faction in a page's address says what goes wrong there.
CHROME = r"""
import base64, json, os, select, signal, sys, threading, time
options = dict(word[2:].partition('=')[::2] for word in sys.argv[1:] if word.startswith('--'))

def title(url):
    if '#ends/' in url:
        sys.exit('no space left')
    if '#missing/' in url:
        return 'ERR_FILE_NOT_FOUND'  # Chrome's own page about it
    return '&lt;kit&gt; is not defined' if '#wrong/' in url else 'done'

if 'hangs' in options:
    print('no answer comes', file=sys.stderr, flush=True)
    threading.Event().wait()
if 'slow' in options:
    while time.process_time() < 1:
        pass

if 'remote-debugging-pipe' not in options:
    url = sys.argv[-1]
    print('<title>%s</title><body><pre id="out">%s</pre></body>' % (title(url), url))
    sys.exit(3 if 'breaks' in options else 0)
if 'ENDS' in os.environ:
    sys.exit('no space left')
if 'REFUSE' in os.environ:
    print('DevTools remote debugging is disallowed by the system admin.', file=sys.stderr, flush=True)
    signal.pause()

def say(**message):
    os.write(4, json.dumps(message).encode() + b'\0')

def loaded(loader):
    say(method='Page.lifecycleEvent', params={'name': 'load', 'loaderId': loader})

url, now, unread, sized, whole = '', '', b'', False, False
while True:
    part = os.read(3, 1 << 16)
    if not part:
        if 'stays' in options:
            threading.Event().wait()
        break
    *orders, unread = (unread + part).split(b'\0')
    for order in map(json.loads, orders):
        method, result = order['method'], {}
        if method == 'Target.createTarget':
            result = {'targetId': 'target'}
        elif method == 'Target.attachToTarget':
            result = {'sessionId': 'page'}
        elif method == 'Emulation.setDeviceMetricsOverride':
            sized = True
        elif method == 'Page.navigate':
            whole = sized  # a part that is added to a loaded page can be missing in its picture
            url = order['params']['url']
            next = title(url).replace('&lt;', '<').replace('&gt;', '>')
            result = {'loaderId': 'asked'}
            if '#missing/' in url:
                result['errorText'] = 'net::ERR_FILE_NOT_FOUND'
            elif '#crashes/' in url:
                print('out of memory in the page', file=sys.stderr, flush=True)
                say(method='Inspector.targetCrashed', params={})
                continue  # nothing else comes from that page
        elif method == 'Runtime.evaluate':
            result = {'result': {'value': now if order['params']['expression'] == 'document.title' else url}}
        elif method == 'Page.captureScreenshot':
            result = {'data': base64.b64encode((url if whole else 'cut').encode()).decode()}
        say(id=order['id'], result=result)
        if method == 'Page.navigate':
            loaded('empty')
            if not ('#slow/' in url and select.select([3], [], [], 0.2)[0]): # who asks this early sees no title
                now = next
            if 'never-loads' not in options:
                loaded('asked')
"""


class Files:
    """The files of render.py, in memory. The log of a Chrome is a pipe, which a program can write like a file."""

    def __init__(self):
        self.folders, self.logs, self.pictures = set(), {}, {}
        self.names = itertools.count()

    def mkdtemp(self, prefix='', dir=None):  # noqa: A002 # the name that tempfile gives it
        nowhere = os.path.abspath('/nowhere')  # on Windows with a drive, as a real one
        folder = os.path.join(dir or nowhere, f'{prefix}{next(self.names)}')
        self.folders.add(folder)
        return folder

    def rmtree(self, folder, ignore_errors):  # noqa: ARG002 # the name that shutil gives it
        self.folders = {other for other in self.folders if not (other + os.sep).startswith(folder + os.sep)}
        for log in [log for log in self.logs if log.startswith(folder + os.sep)]:
            os.close(self.logs.pop(log)[0])

    def open(self, log, mode='r', **_):
        if mode == 'wb':
            end, start = os.pipe()
            os.set_blocking(end, False)
            self.logs[log] = end, []
            return os.fdopen(start, 'wb')
        end, parts = self.logs[log]
        try:
            while part := os.read(end, 1 << 16):
                parts.append(part)
        except BlockingIOError:
            pass  # that is all so far
        return io.BytesIO(b''.join(parts))


class Drawing(unittest.TestCase):
    def setUp(self):
        self.files, self.starts, self.processes = Files(), [], []
        self.odd = {}  # what the first starts do, by their number

        def command(folder, _, *options):
            self.starts.append(folder)
            for option in options:
                if option.startswith('--screenshot='):
                    self.files.pictures[option.partition('=')[2]] = options[-1].encode()
            return [sys.executable, '-S', '-c', CHROME, *self.odd.get(len(self.starts), ()), *options]

        patches = [
            mock.patch.object(render, 'command', command),
            mock.patch.object(render, 'open', self.files.open, create=True),
            mock.patch.object(render, 'tempfile', types.SimpleNamespace(mkdtemp=self.files.mkdtemp)),
            mock.patch.object(render, 'shutil', types.SimpleNamespace(rmtree=self.files.rmtree)),
            mock.patch.object(pathlib.Path, 'write_text', lambda *_, **__: None),
            mock.patch.object(pathlib.Path, 'read_bytes', lambda path: self.files.pictures[str(path)]),
            mock.patch.object(os, 'remove', self.files.pictures.pop),
        ]
        if hasattr(os, 'posix_spawn'):
            spawn = os.posix_spawn

            def spawn_and_note(*words, **options):
                self.processes.append(spawn(*words, **options))
                return self.processes[-1]

            patches.append(mock.patch.object(os, 'posix_spawn', spawn_and_note))
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)

    def tearDown(self):
        self.assertEqual(self.files.folders, set(), 'a folder is left')
        for process in self.processes:
            with self.assertRaises(ProcessLookupError, msg='a Chrome is left'):
                os.kill(process, 0)

    def draw(self, factions, chromes=1):
        """Draws a page for each faction, checks whose picture each one is, and returns how many Chromes it took."""
        with mock.patch.object(render, 'at_once', lambda _: chromes), render.Painter(2) as painter:
            pictures = [painter.picture(faction, 'hud', [], (1920, 1080)) for faction in factions]
            texts = [painter.controls(faction, 'hud', []) for faction in factions]
            painter.finish()
            for faction, picture, text in zip(factions, pictures, texts, strict=True):
                self.assertIn(f'render.html#{faction}/', picture.result().decode())
                self.assertIn(f'extract.html#{faction}/', text.result())
        return len(self.starts)

    def fails(self, faction, words):
        with self.assertRaisesRegex(RuntimeError, words), mock.patch.object(sys, 'stderr', io.StringIO()):
            self.draw([faction])

    @PIPE
    def test_a_chrome_draws_one_page_after_another(self):
        self.assertEqual(self.draw(['uef', 'aeon', 'cybran']), 1)

    @PIPE
    def test_several_draw_at_once(self):
        others = threading.active_count()
        waiting, go = threading.Semaphore(0), threading.Event()
        start, finish = render.Painter.start, render.Painter.finish

        def start_with_the_others(painter):
            waiting.release()
            go.wait()
            return start(painter)

        def finish_when_all_wait(painter):
            # Every page is asked for and none is drawn yet, so each thread of the painter has one and starts a Chrome.
            for _ in range(threading.active_count() - others):
                waiting.acquire()
            go.set()
            finish(painter)

        with (
            mock.patch.object(render.Painter, 'start', start_with_the_others),
            mock.patch.object(render.Painter, 'finish', finish_when_all_wait),
        ):
            self.assertEqual(self.draw([f'faction{i}' for i in range(8)], chromes=4), 4)

    def test_a_page_that_comes_late_still_gets_a_chrome(self):
        draw, go = render.Painter.draw, threading.Event()

        def draw_late(painter, how, url, *size):
            if '#late/' in url:
                go.wait()
            return draw(painter, how, url, *size)

        with (
            mock.patch.object(render, 'at_once', lambda _: 2),
            mock.patch.object(render.Painter, 'draw', draw_late),
            self.each_page_has_a_chrome(),
            render.Painter(2) as painter,
        ):
            late = painter.controls('late', 'hud', [])
            painter.controls('early', 'hud', []).result()
            painter.finish()
            painter.pool.submit(lambda: None).result()  # the other thread has done all that came before
            left = painter.free.qsize()
            if not left:
                painter.free.put(None)  # or this test would never end
            go.set()
            late.result()
        self.assertGreater(left, 0)

    @PIPE
    def test_a_program_with_many_open_files_can_draw(self):
        import fcntl
        import resource

        few, most = resource.getrlimit(resource.RLIMIT_NOFILE)
        resource.setrlimit(resource.RLIMIT_NOFILE, (4096, most))
        self.addCleanup(resource.setrlimit, resource.RLIMIT_NOFILE, (few, most))
        taken = [os.open(os.devnull, os.O_RDONLY)]
        while taken[-1] < 1024:
            taken.append(fcntl.fcntl(taken[0], fcntl.F_DUPFD_CLOEXEC, 0))
        try:
            self.draw(['uef'])
        finally:
            for each in taken:
                os.close(each)

    @PIPE
    def test_a_policy_against_the_pipe_takes_a_chrome_for_each_page(self):
        with mock.patch.dict(os.environ, REFUSE='1'):
            self.assertEqual(self.draw(['uef', 'aeon']), 1 + 4)

    @PIPE
    def test_the_end_of_the_empty_page_does_not_count(self):
        self.draw(['slow'])

    def test_where_there_is_no_pipe_each_page_has_a_chrome(self):
        with self.each_page_has_a_chrome():
            self.assertEqual(self.draw(['uef', 'aeon'], chromes=2), 4)
            self.fails('wrong', '<kit> is not defined')
            self.fails('ends', 'no space left')

    def each_page_has_a_chrome(self):
        # Only render.py loses it: on Linux the subprocess module takes it from there too.
        without = types.SimpleNamespace(**{name: what for name, what in vars(os).items() if name != 'posix_spawn'})
        return mock.patch.object(render, 'os', without)

    def odd_starts(self, odd, looks=3):
        """Draws a page, with `odd` starts that behave as they say, on a computer that has a thread to spare. Returns
        the number of starts and what was told."""
        self.starts.clear()
        self.odd = odd
        with (
            mock.patch.multiple(render, LOOK=0.1, LOOKS=looks),
            mock.patch.object(render.Machine, 'has_room', lambda _: True),
            mock.patch.object(sys, 'stderr', io.StringIO()) as told,
        ):
            return self.draw(['uef']), told.getvalue()

    STUCK = r'(?s)waited in 3 looks.* s of processor time.*no answer comes'

    @PIPE
    def test_one_that_hangs_is_started_again(self):
        starts, told = self.odd_starts({1: ['--hangs']})
        self.assertEqual(starts, 1 + 1)
        self.assertRegex(told, self.STUCK + '.*Another Chrome starts')

    def test_one_that_hangs_is_started_again_for_each_page(self):
        with self.each_page_has_a_chrome():
            starts, told = self.odd_starts({1: ['--hangs']})
        self.assertEqual(starts, 2 + 1)
        self.assertRegex(told, self.STUCK + '.*Another Chrome starts')

    @PIPE
    def test_one_whose_page_never_loads_is_replaced(self):
        starts, told = self.odd_starts({1: ['--never-loads']})
        self.assertEqual(starts, 1 + 1)
        self.assertRegex(told, 'waited in 3 looks')

    @PIPE
    def test_one_that_does_not_end_is_ended(self):
        starts, told = self.odd_starts({1: ['--stays']})
        self.assertEqual(starts, 1)
        self.assertRegex(told, 'waited in 3 looks')

    def test_one_that_ends_with_an_error_is_replaced(self):
        with self.each_page_has_a_chrome():
            starts, told = self.odd_starts({1: ['--breaks']})
            self.assertEqual(starts, 2 + 1)
            self.assertIn('Chrome ended with status 3', told)
            with self.assertRaisesRegex(render.Failed, 'status 3'):
                self.odd_starts({start: ['--breaks'] for start in range(1, 9)})

    @PIPE
    def test_a_second_one_that_hangs_is_an_error(self):
        with self.assertRaisesRegex(render.Failed, self.STUCK):
            self.odd_starts({start: ['--hangs'] for start in range(1, 9)})

    def test_a_second_one_that_hangs_is_an_error_for_each_page(self):
        with self.each_page_has_a_chrome(), self.assertRaisesRegex(render.Failed, self.STUCK):
            self.odd_starts({start: ['--hangs'] for start in range(1, 9)})

    @PIPE
    def test_a_slow_one_is_left_alone(self):
        self.assertEqual(self.odd_starts({1: ['--slow']}, looks=50), (1, ''))

    def test_a_slow_one_is_left_alone_for_each_page(self):
        with self.each_page_has_a_chrome():
            self.assertEqual(self.odd_starts({1: ['--slow'], 2: ['--slow']}, looks=50), (2, ''))

    @PIPE
    def test_a_failure_says_why(self):
        self.fails('wrong', '<kit> is not defined')
        self.fails('ends', 'no space left')

    @PIPE
    def test_a_page_that_crashes_is_an_error(self):
        # Looks often, so that a crash that nobody notices is a Chrome that hangs, and not a test that does.
        with (
            mock.patch.multiple(render, LOOK=0.1, LOOKS=3),
            mock.patch.object(render.Machine, 'has_room', lambda _: True),
        ):
            self.fails('crashes', r'(?s)The page crashed in Chrome:.*out of memory in the page')

    @PIPE
    def test_a_page_whose_file_is_missing_is_an_error(self):
        self.fails('missing', r'(?s)could not draw .*#missing/.*net::ERR_FILE_NOT_FOUND')

    def test_a_page_whose_file_is_missing_is_an_error_for_each_page(self):
        with self.each_page_has_a_chrome():
            self.fails('missing', r'(?s)could not draw .*#missing/.*ERR_FILE_NOT_FOUND')

    @PIPE
    def test_a_start_that_fails_leaves_nothing_open(self):
        before = len(os.listdir('/dev/fd'))
        with mock.patch.dict(os.environ, ENDS='1'):
            self.fails('uef', 'no space left')
        with mock.patch.object(render, 'command', lambda *_: ['/no/chrome']), self.assertRaises(FileNotFoundError):
            self.draw(['uef'])
        self.assertEqual(len(os.listdir('/dev/fd')), before)


class Watching(unittest.TestCase):
    """When a Chrome counts as stuck, with a clock and processes that exist only here."""

    def looks(self, share, room=True, seen=lambda _: 0):
        """How many looks it takes until one that uses `share` of a thread is ended, None when it never is."""
        now = [0]
        processes = mock.Mock(used=lambda: now[0] * share, list=lambda: [(7, now[0] * share, 'chrome')])
        with (
            mock.patch.object(render, 'time', types.SimpleNamespace(monotonic=lambda: now[0])),
            mock.patch.object(render.Machine, 'has_room', lambda _: room),
        ):
            watch = render.Watch(processes)
            for look in range(1, 10 * render.LOOKS):
                now[0] += render.LOOK
                if watch.look(seen(look)):
                    processes.end.assert_called_once_with()
                    return look
        processes.end.assert_not_called()
        return None

    def test_one_that_waits_is_stuck(self):
        self.assertEqual(self.looks(0), render.LOOKS)
        self.assertEqual(self.looks(0.03), render.LOOKS)  # what the timers of a real one used

    def test_one_that_works_is_not(self):
        self.assertIsNone(self.looks(0.5))

    def test_one_that_gets_no_processor_is_not(self):
        self.assertIsNone(self.looks(0.01, room=False))

    def test_one_that_sends_something_is_not(self):
        self.assertIsNone(self.looks(0.03, seen=lambda look: look // 20))

    def test_the_computer_has_room_when_a_thread_is_idle(self):
        for load, room in ((7.0, True), (7.5, False)):
            with (
                mock.patch.object(os, 'getloadavg', lambda load=load: (load, 0, 0), create=True),
                mock.patch.object(os, 'cpu_count', lambda: 8),
            ):
                self.assertIs(render.Machine().has_room(), room)


class Command(unittest.TestCase):
    def test_a_window_is_higher_than_its_picture(self):
        run = mock.Mock(side_effect=render.Failed('looked at'))
        with self.assertRaises(render.Failed):
            render.ChromeForEachPage.picture(types.SimpleNamespace(folder='folder', run=run), 'page', (1920, 1080))
        width, height = run.call_args.args[1]
        self.assertEqual(width, 1920)
        self.assertGreaterEqual(height, 1080 + 87)  # the rows that a window's bars take while its page loads

    def test_chrome_stays_off_the_network(self):
        with mock.patch.object(render, 'chrome', lambda: 'chrome'):
            self.assertIn('--host-resolver-rules=MAP * ^NOTFOUND', render.command('folder', 2))

    def test_one_that_is_installed_for_one_user_is_looked_for(self):
        name = r'\Google\Chrome\Application\chrome.exe'
        self.assertIn(os.path.expandvars('%LOCALAPPDATA%') + name, render.CHROME_CANDIDATES)

    def test_only_a_program_is_a_chrome(self):
        with mock.patch.object(render, 'CHROME_CANDIDATES', ['.', sys.executable]):
            with mock.patch.dict(os.environ, CHROME='.'), self.assertRaisesRegex(SystemExit, 'CHROME is no program'):
                render.chrome()
            self.assertEqual(render.chrome(), sys.executable)

    def with_policy(self, folder, shell, **environment):
        """The program that draws where Google Chrome is installed and a policy names `folder`."""
        google = r'C:\Program Files\Google\Chrome\Application\chrome.exe'
        with (
            mock.patch.object(render, 'CHROME_CANDIDATES', [environment.get('CHROME', ''), google]),
            mock.patch.object(render, 'policy_folder', lambda: folder),
            mock.patch.object(render, 'headless_shell', lambda: shell),
            mock.patch.object(os.path, 'isfile', lambda _: True),
            mock.patch.object(os, 'access', lambda *_: True),
            mock.patch.dict(os.environ, environment),
        ):
            if not environment:
                os.environ.pop('CHROME', None)
            return render.chrome()

    def test_a_chrome_that_a_policy_gives_the_users_profile_does_not_draw(self):
        self.assertIn('Google', self.with_policy(None, 'shell'))
        self.assertEqual(self.with_policy('profile', 'shell'), 'shell')
        self.assertEqual(self.with_policy('profile', 'shell', CHROME='mine'), 'mine')
        with self.assertRaisesRegex(SystemExit, 'UserDataDir.* use profile,.*playwright install'):
            self.with_policy('profile', None)

    def test_the_newest_headless_shell_is_taken(self):
        with tempfile.TemporaryDirectory() as folder:
            for age, name in enumerate(('new', 'old')):
                path = os.path.join(folder, name)
                pathlib.Path(path).touch()
                os.utime(path, (1000 - age, 1000 - age))
            with mock.patch.object(render, 'HEADLESS_SHELLS', [os.path.join(folder, '*')]):
                self.assertEqual(os.path.basename(render.headless_shell()), 'new')
            with mock.patch.object(render, 'HEADLESS_SHELLS', [os.path.join(folder, 'none*')]):
                self.assertIsNone(render.headless_shell())


class Versions(unittest.TestCase):
    @unittest.skipUnless(os.name == 'nt', 'elsewhere Chrome answers itself')
    def test_the_version_stands_in_the_program(self):
        self.assertRegex(render.version(sys.executable), r'^Chrome [1-9]\d*\.\d+\.\d+\.\d+$')
        self.assertIn('unknown version', render.version(__file__))

    def test_two_chromes_of_one_version_differ(self):
        # build.py asks for the versions of packages that this test does not need.
        packages = {name: types.SimpleNamespace(__version__='1', Image=None) for name in ('numpy', 'PIL')}
        told = []
        with mock.patch.dict(sys.modules, packages):
            import build

            for program in ('/one/chrome', '/another/chrome'):
                with (
                    mock.patch.object(render, 'chrome', lambda program=program: program),
                    mock.patch.object(render, 'version', lambda _: 'Google Chrome 1'),
                ):
                    told.append(list(build.versions()))
        self.assertEqual(told[0][0], told[1][0])
        self.assertNotEqual(told[0], told[1])


class HowMany(unittest.TestCase):
    """The guard of render.at_once()."""

    def at_once(self, threads, gigabytes, jobs=None):
        with (
            mock.patch.object(os, 'cpu_count', lambda: threads),
            mock.patch.object(os, 'sched_getaffinity', lambda _: set(range(threads)), create=True),
            mock.patch.object(render, 'group_limits', lambda _: ([], [])),
            mock.patch.object(render, 'memory', lambda: gigabytes << 30),
        ):
            return render.at_once(jobs)

    def test_it_follows_the_threads(self):
        self.assertEqual([self.at_once(threads, 1024) for threads in (1, 2, 10, 64)], [1, 1, 5, 32])

    def test_it_follows_the_jobs_of_the_build(self):
        self.assertEqual([self.at_once(10, 1024, jobs) for jobs in (1, 4, 20)], [1, 2, 10])

    def test_it_follows_the_memory(self):
        self.assertEqual([self.at_once(64, gigabytes) for gigabytes in (1, 8, 16)], [1, 4, 8])
        self.assertGreater(render.memory(), 1 << 28)

    def test_a_container_has_less_than_its_computer(self):
        root = '/sys/fs/cgroup'
        no_limit = '9223372036854771712'
        for files, limits in (
            ({}, ([], [])),
            (
                {
                    '/proc/self/cgroup': '0::/a/b\n',
                    root + '/a/cpu.max': '150000 100000\n',
                    root + '/a/memory.max': '2147483648\n',
                    root + '/a/b/cpu.max': 'max 100000\n',
                    root + '/a/b/memory.max': 'max\n',
                },
                ([2], [2 << 30]),
            ),
            # Version 1, in a container: the group's folder is not there, its limits are in the root.
            (
                {
                    '/proc/self/cgroup': '4:memory:/docker/a\n3:cpu,cpuacct:/docker/a\n2:cpuset:/docker/a\n',
                    root + '/memory/memory.limit_in_bytes': '2147483648\n',
                    root + '/cpu/cpu.cfs_quota_us': '50000\n',
                    root + '/cpu/cpu.cfs_period_us': '100000\n',
                },
                ([1], [2 << 30]),
            ),
            (
                {
                    '/proc/self/cgroup': '4:memory:/\n3:cpu:/\n',
                    root + '/memory/memory.limit_in_bytes': no_limit,
                    root + '/cpu/cpu.cfs_quota_us': '-1\n',
                    root + '/cpu/cpu.cfs_period_us': '100000\n',
                },
                ([], [int(no_limit)]),
            ),
        ):
            with self.subTest(files=files):
                self.assertEqual(render.group_limits(lambda path, files=files: files.get(path, '')), limits)


class Needs(unittest.TestCase):
    def test_a_python_without_what_the_drawing_calls_is_named_before_the_build(self):
        folder = os.path.dirname(os.path.abspath(__file__))
        build = os.path.join(folder, 'build.py')
        with open(os.path.join(folder, '..', '..', 'cmake', 'settings', 'tools.cmake'), encoding='utf-8') as file:
            oldest = re.search(r'^scfa_tool\(ALL python RELEASE ([0-9.]+)', file.read(), re.MULTILINE).group(1)
        with (
            mock.patch.object(sys, 'version_info', (3, 8, 20)),
            mock.patch.object(sys, 'argv', [build, '--check']),
            self.assertRaisesRegex(
                SystemExit, '^Python %s or newer is missing, this is 3\\.8\\.20$' % re.escape(oldest)
            ),
        ):
            runpy.run_path(build, run_name='__main__')

    def test_what_draws_is_named_when_it_is_too_old(self):
        build = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'build.py')
        for module, version, answer in (
            ('PIL', '9.5.0', r'^Pillow [0-9.]+ or newer is missing, this is 9\.5\.0$'),
            ('numpy', '1.21.6', r'^NumPy [0-9.]+ or newer is missing, this is 1\.21\.6$'),
        ):
            newest = {name: types.SimpleNamespace(__version__='99.0') for name in ('numpy', 'PIL')}
            newest[module] = types.SimpleNamespace(__version__=version)
            with (
                self.subTest(module=module),
                mock.patch.dict(sys.modules, newest),
                mock.patch.object(sys, 'argv', [build, '--check']),
                self.assertRaisesRegex(SystemExit, answer),
            ):
                runpy.run_path(build, run_name='__main__')


if __name__ == '__main__':
    unittest.main()

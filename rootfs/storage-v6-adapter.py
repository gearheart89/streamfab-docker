"""Version 6 setup components, isolated from the version 7 path.

Window navigation and first-install dispatch are still under development.
"""
import os
import importlib.util
import re
import subprocess
import time


class TrayWatcher:
    def __init__(self, cancelled, *, environ=None, popen=None):
        self.cancelled = cancelled
        self.environ = os.environ if environ is None else environ
        self.popen = subprocess.Popen if popen is None else popen
        self.started = False

    def start_tray_watch(self):
        if self.started or self.cancelled():
            return False
        if (self.environ.get('STREAMFAB_RECOVERY_CONTROLS', '1') != '1' or
                self.environ.get('STREAMFAB_VIRTUAL_DESKTOP', '1') != '1'):
            return False
        try:
            self.popen(['/usr/local/bin/streamfab-control', 'watch'],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       start_new_session=True)
        except OSError:
            print('Storage setup: version 6 tray controller could not start', flush=True)
            return False
        self.started = True
        print('Storage setup: version 6 tray watcher requested', flush=True)
        return True


class Navigation:
    """Version 6 state machine; the bridge validates each action's target."""
    def __init__(self, bridge, cancelled, timeout=600):
        self.bridge = bridge
        self.cancelled = cancelled
        self.timeout = timeout
        self.start_tray_watch = lambda: None

    def close(self):
        self.bridge.close()

    def settings_closed(self, handle):
        return all(w['handle'] != handle for w in self.bridge.windows())

    def open_settings(self):
        deadline = time.monotonic() + self.timeout
        opened = False
        blocked_updater = (None, 0)
        while time.monotonic() < deadline:
            if self.cancelled():
                raise RuntimeError('version 6 setup canceled')
            windows = self.bridge.windows()
            updater = [w for w in windows if w['kind'] == 'updater' and w['enabled']]
            if len(updater) > 1:
                raise RuntimeError('version 6 updater window ambiguous')
            if updater:
                # The action repeats the complete unique-offer validation and
                # clicks only after it succeeds; a separate probe duplicates it.
                result = self.bridge.prompt('cancel-updater', updater[0]['handle'])
                if result == 8:
                    previous, count = blocked_updater
                    count = count + 1 if previous == updater[0]['handle'] else 1
                    blocked_updater = (updater[0]['handle'], count)
                    if count >= 3:
                        raise RuntimeError('version 6 updater remains obscured')
                else:
                    blocked_updater = (None, 0)
                if result in (3, 4, 7, 8):
                    time.sleep(.5)
                    continue
                if result != 0:
                    raise RuntimeError('version 6 updater could not be dismissed')
                self.bridge.wait_closed(updater[0]['handle'])
                continue
            app = [w for w in windows if w['kind'] == 'app' and w['enabled']]
            settings = [w for w in app if w['settings'] and w['owner']]
            if settings:
                if len(settings) != 1:
                    raise RuntimeError('version 6 settings window ambiguous')
                if not opened:
                    raise RuntimeError('version 6 settings already open; unsaved changes unknown')
                return settings[0]['handle']
            owned = [w for w in app if w['owner']]
            unowned = [w for w in app if not w['owner']]
            if len(unowned) > 1:
                # Startup may briefly expose a splash and the real app together.
                # Wait without clicking until the window set is unambiguous.
                time.sleep(.5)
                continue
            candidates = [w for w in owned if not (len(unowned) == 1 and
                          w['owner'] == unowned[0]['handle'] and w['pid'] == unowned[0]['pid'] and
                          w['rect'] == unowned[0]['rect'])]
            starts = []
            stale = False
            if len(candidates) == 1:
                # The guarded action performs the same complete scan as the
                # probe; with one candidate it can safely do the scan once.
                handle = candidates[0]['handle']
                self.start_tray_watch()
                result = self.bridge.prompt('start', handle)
                if result == 0:
                    self.bridge.wait_closed(handle)
                    continue
                if result in (3, 7, 8):
                    time.sleep(.5)
                    continue
                if result not in (4, 20):
                    raise RuntimeError('version 6 authorization state ambiguous')
            else:
                for window in candidates:
                    result = self.bridge.prompt('probe-start', window['handle'])
                    if result == 0:
                        starts.append(window)
                    elif result == 3:
                        stale = True
                        break
                    elif result not in (4, 20):
                        raise RuntimeError('version 6 authorization state ambiguous')
            if stale:
                time.sleep(.5)
                continue
            if len(starts) > 1:
                raise RuntimeError('version 6 authorization window ambiguous')
            if starts:
                handle = starts[0]['handle']
                # Start the tray watcher before leaving authorization, so it
                # can dock the real icon as soon as the main window creates it.
                self.start_tray_watch()
                result = self.bridge.prompt('start', handle)
                if result in (3, 4, 7, 8):
                    time.sleep(.5)
                    continue
                if result != 0:
                    raise RuntimeError('version 6 authorization prompt could not be dismissed')
                self.bridge.wait_closed(handle)
                continue
            if unowned:
                handle = unowned[0]['handle']
                result = self.bridge.prompt('try', handle)
                if result == 0:
                    self.bridge.wait_closed(handle)
                    continue
                if result in (3, 4, 7, 8):
                    # This window does not yet have the welcome window's
                    # required class/ownership. No input was sent; rediscover
                    # as startup can temporarily expose other Qt windows.
                    time.sleep(.5)
                    continue
                if result not in (6, 20):
                    raise RuntimeError('version 6 welcome prompt could not be dismissed')
                unexpected = [w for w in owned if not (
                    w['owner'] == handle and w['pid'] == unowned[0]['pid'] and
                    w['rect'] == unowned[0]['rect'])]
                if unexpected:
                    raise RuntimeError('unexpected version 6 owned window')
                self.start_tray_watch()
                self.bridge.open_settings_menu(handle)
                opened = True
                continue
            time.sleep(.5)
        raise RuntimeError('version 6 settings did not become ready')


class Bridge:
    """Read-only discovery and guarded version 6 Wine helper calls."""
    def __init__(self, base):
        self.base = base
        self.launchers = []

    def close(self):
        pass

    def _path(self, path):
        return 'Z:' + str(path).replace('/', '\\')

    def _launch(self, binary, *args):
        self.base.check()
        if self.base.desktop is None:
            self.base.desktop = subprocess.check_output(['/usr/local/bin/streamfab-desktop-size'],
                                                       text=True, timeout=10).strip()
        if not re.fullmatch(r'\d{3,5}x\d{3,5}', self.base.desktop):
            raise RuntimeError('desktop dimensions unavailable')
        self.launchers = [p for p in self.launchers if p.poll() is None]
        self.launchers.append(subprocess.Popen(
            ['wine', 'explorer', '/desktop=StreamFab,' + self.base.desktop,
             'Z:\\opt\\streamfab\\StreamFabV6-' + binary + '.exe', *args],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))

    def _new_report(self, label):
        self.base.counter += 1
        return self.base.directory / ('v6-' + label + '-' + str(self.base.counter))

    def _read_report(self, report, terminator, timeout=65):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            self.base.check()
            try:
                text = report.read_text(encoding='utf-8-sig')
                if text.endswith(terminator):
                    return text
            except (OSError, UnicodeError):
                pass
            time.sleep(.1)
        raise RuntimeError('version 6 helper timed out; outcome unknown')

    def windows(self):
        report = self._new_report('windows')
        self._launch('windows', self._path(report))
        text = self._read_report(report, 'complete\n', timeout=30)
        result = []
        pattern = (r'window=([0-9A-Fa-f]+) kind=(app|updater) pid=(\d+) enabled=([01]) '
                   r'owner=([0-9A-Fa-f]+) settings=([01]) rect=(-?\d+),(-?\d+),(-?\d+),(-?\d+)')
        for line in text.splitlines():
            if line == 'complete':
                continue
            match = re.fullmatch(pattern, line)
            if not match:
                raise RuntimeError('version 6 window report ambiguous')
            owner = int(match.group(5), 16)
            result.append(dict(handle='0x' + format(int(match.group(1), 16), 'x'), kind=match.group(2),
                               pid=int(match.group(3)), enabled=match.group(4) == '1',
                               owner=('0x' + format(owner, 'x')) if owner else None,
                               settings=match.group(6) == '1',
                               rect=tuple(int(match.group(i)) for i in range(7, 11))))
        return result

    def prompt(self, action, handle):
        report = self._new_report(action)
        start = time.monotonic()
        self._launch('prompt', action, handle, self._path(report))
        text = self._read_report(report, '\n')
        match = re.fullmatch(r'result=(\d+) matches=\d+ nodes=\d+ incomplete=[01]\s*', text)
        if not match:
            raise RuntimeError('invalid version 6 prompt report')
        result = int(match.group(1))
        print(f'Storage setup v6: {action} result={result} elapsed={time.monotonic()-start:.1f}s', flush=True)
        return result

    def wait_closed(self, handle):
        return self.base.wait(lambda: all(w['handle'].lower() != handle.lower() for w in self.windows()))

    def open_settings_menu(self, handle):
        if not self.base.input_locked():
            raise RuntimeError('viewer input is not locked')
        spec = importlib.util.spec_from_file_location('v6_menu', '/opt/streamfab/storage-v6-menu.py')
        if spec is None or spec.loader is None:
            raise RuntimeError('version 6 menu recognition unavailable')
        menu = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(menu)
        titlebar = self._new_report('titlebar')
        self._launch('titlebar', handle, self._path(titlebar))
        text = self._read_report(titlebar, 'probe-complete\n')
        if not re.search(r'^nodes=\d+ buttons=\d+ incomplete=0$', text, re.M):
            raise RuntimeError('version 6 titlebar scan incomplete')
        rects = [tuple(map(int, match)) for match in re.findall(
            r'^button=\d+ depth=\d+ name_empty=1 rect=(\d+),(\d+),(\d+),(\d+)$', text, re.M)]
        with menu.NoticeReservation(rects) as reservation:
            target = menu.menu_glyph(rects, self.base.cancelled)
            popup = self._new_report('popup')
            ready = self._new_report('popup-ready')
            request = self._new_report('popup-request')
            response = self._new_report('popup-response')
            button_report = self._new_report('menu-button')
            # Both Wine helpers must already be running before the popup appears:
            # starting one afterward caused Qt to close the menu in live testing.
            self._launch('popup-watch', self._path(popup))
            self._launch('popup-session', self._path(request), self._path(response), self._path(ready))
            self._read_report(ready, 'ready\n', timeout=30)
            if not self.base.input_locked():
                raise RuntimeError('viewer input lock lost')
            self._launch('menu-button', handle, *[str(v) for v in target], self._path(button_report))
            button_text = self._read_report(button_report, '\n', timeout=30)
            if not re.fullmatch(r'result=0\s*', button_text):
                raise RuntimeError('version 6 menu button could not be clicked')
            popup_text = self._read_report(popup, '\n', timeout=120)
            if not re.fullmatch(r'\d+ \d+ \d+ \d+\s*', popup_text):
                raise RuntimeError('version 6 popup geometry ambiguous')
            rect = tuple(map(int, popup_text.split()))
            reservation.include(rect)
            x, y, width, height = menu.settings_label(rect, self.base.cancelled)
            if not (rect[0] <= x < x+width <= rect[2] and rect[1] <= y < y+height <= rect[3]):
                raise RuntimeError('version 6 Settings label outside popup')
            if not self.base.input_locked():
                raise RuntimeError('viewer input lock lost')
            values = (*rect, x + width//2, y + height//2)
            temporary = request.with_suffix('.tmp')
            temporary.write_text(' '.join(map(str, values)), encoding='ascii')
            os.replace(temporary, request)
            response_text = self._read_report(response, '\n', timeout=30)
            if not re.match(r'^result=0\n', response_text):
                raise RuntimeError('version 6 Settings selection failed')


class WineUI(TrayWatcher):
    """Version 6 settings actions; navigation is supplied separately."""
    def __init__(self, base, navigator):
        super().__init__(base.cancelled)
        self.base = base
        self.navigator = navigator
        self.navigator.start_tray_watch = self.start_tray_watch
        self.settings_window = None

    def close(self):
        self.navigator.close()
        self.base.close()

    def prepare_destinations(self, output, temp):
        return self.base.prepare_destinations(output, temp)

    def wait_for_saved(self, settings, predicate):
        return self.base.wait_for_saved(settings, predicate)

    def open_storage(self):
        self.base.check()
        self.settings_window = self.navigator.open_settings()
        return self.settings_window is not None

    def invoke_settings(self, action):
        self.base.check()
        if self.settings_window is None:
            raise RuntimeError('version 6 settings window unavailable')
        self.base.counter += 1
        report = self.base.directory / ('v6-settings-' + str(self.base.counter))
        wine_report = 'Z:' + str(report).replace('/', '\\')
        if self.base.desktop is None:
            self.base.desktop = subprocess.check_output(['/usr/local/bin/streamfab-desktop-size'],
                                                       text=True, timeout=10).strip()
        if not re.fullmatch(r'\d{3,5}x\d{3,5}', self.base.desktop):
            raise RuntimeError('desktop dimensions unavailable')
        start = time.monotonic()
        subprocess.Popen(['wine', 'explorer', '/desktop=StreamFab,' + self.base.desktop,
                          'Z:\\opt\\streamfab\\StreamFabV6-settings.exe', action,
                          str(self.settings_window), wine_report],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        deadline = time.monotonic() + 65
        while time.monotonic() < deadline:
            self.base.check()
            try:
                text = report.read_text(encoding='ascii')
            except (OSError, UnicodeError):
                time.sleep(.2)
                continue
            if not text.endswith('\n'):
                time.sleep(.1)
                continue
            match = re.fullmatch(r'result=(\d+) nodes=\d+ temp=\d+ output=\d+ checkbox=\d+ ok=\d+ fields=\d+ buttons=\d+ incomplete=[01]\s*', text)
            if match:
                result = int(match.group(1))
                print(f'Storage setup v6: {action} result={result} elapsed={time.monotonic()-start:.1f}s', flush=True)
                return result
            raise RuntimeError('invalid version 6 settings response')
        raise RuntimeError('version 6 action timed out; outcome unknown')

    def picker_open(self):
        result = self.invoke_settings('probe-picker')
        if result not in (0, 20):
            raise RuntimeError('version 6 picker state ambiguous')
        return result == 0

    def select_directory(self, key, value):
        actions = {'DVDFabTmpDir': ('temp', 'select-temp', 'E:/StreamFab'),
                   'DRMDownloaderOutputPath': ('output', 'select-output', 'D:/Downloads')}
        if key not in actions or value != actions[key][2] or self.picker_open():
            return False
        button, choose, _ = actions[key]
        if self.invoke_settings(button) != 0:
            return False
        self.base.wait(self.picker_open)
        if self.invoke_settings(choose) != 0:
            return False
        return self.base.wait(lambda: not self.picker_open())

    def toggle_folder_opening(self):
        return self.invoke_settings('checkbox') == 0

    def _close_settings(self, action):
        if self.invoke_settings(action) != 0:
            return False
        result = self.base.wait(lambda: self.navigator.settings_closed(self.settings_window))
        self.settings_window = None
        return result

    def save_changes(self):
        return self._close_settings('ok')

    def discard_unchanged_settings(self):
        return self._close_settings('cancel')

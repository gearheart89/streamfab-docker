"""Fail-closed Wine UI adapter for the first-install storage flow."""
import configparser
import os
import re
import subprocess
import tempfile
import time
from pathlib import Path


class AdapterError(Exception):
    pass


class SavedSettings:
    def __init__(self, prefix):
        self.path = Path(prefix) / 'drive_c/users/app/AppData/Roaming/DVDFab/StreamFab/StreamFab.ini'

    def read(self):
        parser = configparser.RawConfigParser(interpolation=None, strict=True)
        try:
            with self.path.open(encoding='utf-8-sig') as source:
                parser.read_file(source)
            return {key: parser.get('General', key, fallback='') for key in
                    ('DVDFabTmpDir', 'DRMDownloaderOutputPath', 'OpenFolderAfterFinish')}
        except (OSError, UnicodeError, configparser.Error):
            return None


class WineUI:
    """Actions return only after the next observable state, or fail closed."""
    def __init__(self, prefix, cancelled, timeout=90, progress=None, input_locked=None):
        self.prefix = Path(prefix)
        self.cancelled = cancelled
        self.timeout = timeout
        self.progress = progress
        self.input_locked = input_locked or (lambda: False)
        self.clean_scan = None
        self.directory = Path(tempfile.mkdtemp(prefix='streamfab-ui-', dir='/tmp'))
        self.counter = 0
        self.app = None
        self.installed_major = None
        self.driver = '/opt/streamfab/StreamFabStorageUI.exe'
        self.desktop = None
        self.session_started = False
        self.session_unavailable = False
        self.session_launched = False
        self.launchers = []

    def launch_driver(self, action, app, report):
        try:
            # Wine's explorer launcher may stay alive while it hands off the
            # executable. Its lifetime is not the completion signal: the
            # uniquely named report (or session ready file) is.
            self.launchers = [p for p in self.launchers if p.poll() is None]
            self.launchers.append(subprocess.Popen(
                ['wine', 'explorer', '/desktop=StreamFab,' + self.desktop,
                 'Z:\\opt\\streamfab\\StreamFabStorageUI.exe', action, str(app), report],
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        except OSError as exc:
            raise AdapterError(f'could not launch UI driver for {action}: {type(exc).__name__}') from exc

    def close(self):
        # The Wine worker may outlive its launcher. Signal it explicitly.
        if self.session_launched:
            (self.directory / 'quit').touch(exist_ok=True)

    def start_session(self):
        if self.session_unavailable:
            return False
        if self.session_started:
            return True
        self.check()
        if self.desktop is None:
            self.desktop = subprocess.check_output(['/usr/local/bin/streamfab-desktop-size'],
                                                   text=True, timeout=10).strip()
            if not re.fullmatch(r'\d{3,5}x\d{3,5}', self.desktop):
                raise AdapterError('desktop dimensions unavailable')
        wine_dir = 'Z:' + str(self.directory).replace('/', '\\')
        self.session_launched = True
        try:
            self.launch_driver('session', self.app, wine_dir)
        except AdapterError:
            self.session_unavailable = True
            self.close()
            return False
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            self.check()
            if (self.directory / 'ready').is_file():
                self.session_started = True
                return True
            time.sleep(.1)
        # No request was sent, so the legacy path is safe. A late worker sees
        # quit and exits without receiving any input request.
        self.session_unavailable = True
        self.close()
        print('Storage setup: cached session unavailable; using fresh searches', flush=True)
        return False

    def invoke_cached(self, action):
        self.check()
        started = time.monotonic()
        self.counter += 1
        request_id = self.counter
        temporary = self.directory / 'request.tmp'
        request = self.directory / 'request'
        response = self.directory / ('response-' + str(request_id))
        try:
            temporary.write_text(f'{request_id} {action}\n', encoding='ascii')
            os.replace(temporary, request)
        except OSError as exc:
            raise AdapterError('could not submit cached UI request') from exc
        deadline = time.monotonic() + 65
        while time.monotonic() < deadline:
            self.check()
            try:
                text = response.read_text(encoding='ascii')
            except (OSError, UnicodeError):
                time.sleep(.1)
                continue
            match = re.fullmatch(r'result=(\d+) rebuilt=(\d+) nodes=(\d+)'
                                 r'(?: reason=(\d+))?(?: state=(\d+))?(?: clean=(-?\d+))?\s*', text)
            if match:
                result, rebuilt, nodes = map(int, match.groups()[:3])
                detail = f' reason={match.group(4)}' if match.group(4) is not None else ''
                print(f'Storage setup: {action} result={result} cache_rebuilt={rebuilt} nodes={nodes}{detail} elapsed={time.monotonic() - started:.1f}s', flush=True)
                flags = int(match.group(5) or 0)
                if action == 'probe-temp':
                    clean = int(match.group(6) or -1)
                    self.clean_scan = bool(clean) if (result == 0 and rebuilt and clean in (0, 1)
                                                      and getattr(self, 'input_locked', lambda: False)()) else None
                return result, 0, 0, 0, flags
            raise AdapterError('invalid cached UI response')
        # A click may already have been queued. Never retry an unacknowledged
        # request through another process.
        raise AdapterError('cached UI request timed out; action outcome unknown')

    def check(self):
        if self.cancelled():
            raise AdapterError('setup canceled')

    def invoke(self, action, app='0'):
        self.check()
        if action != 'probe-temp':
            self.clean_scan = None
        cached_actions = ('state', 'trial', 'license', 'account', 'probe-account', 'probe-temp', 'temp', 'output', 'disable-folder', 'save')
        if action == 'probe-save' and getattr(self, 'cached_save_used', False):
            cached_actions += ('probe-save',)
        if (action in cached_actions and
                self.app is not None and self.start_session()):
            result = self.invoke_cached(action)
            if action == 'save' and result[0] == 0:
                self.cached_save_used = True
            if result[0] not in (6, 50):
                return result
            # Both results are explicit acknowledgements that no input was
            # sent. Stop this session so unsupported guards do not repeatedly
            # add a full scan before the fresh-search fallback.
            self.session_unavailable = True
            self.close()
            self.session_started = False
            print('Storage setup: cached control could not be verified; using fresh search', flush=True)
        return self.invoke_fresh(action, app)

    def invoke_fresh(self, action, app='0'):
        self.check()
        started = time.monotonic()
        self.counter += 1
        report = self.directory / (str(self.counter) + '.txt')
        wine_report = 'Z:' + str(report).replace('/', '\\')
        if self.desktop is None:
            self.desktop = subprocess.check_output(['/usr/local/bin/streamfab-desktop-size'],
                                                   text=True, timeout=10).strip()
            if not re.fullmatch(r'\d{3,5}x\d{3,5}', self.desktop):
                raise AdapterError('desktop dimensions unavailable')
        self.launch_driver(action, app, wine_report)
        deadline = time.monotonic() + 65
        while time.monotonic() < deadline:
            self.check()
            try:
                text = report.read_text(encoding='ascii')
            except (OSError, UnicodeError):
                time.sleep(.2)
                continue
            match = re.fullmatch(r'result=(\d+) hwnd=([0-9A-Fa-f]+) count=(\d+) major=(\d+) state=(\d+)\s*', text)
            if match:
                result = tuple(int(match.group(i), 16 if i == 2 else 10) for i in range(1, 6))
                state = f' state={result[4]}' if action == 'state' else ''
                path = (' path=fast' if result[2] == 1 else ' path=full') if action in ('storage', 'probe-storage') else ''
                print(f'Storage setup: {action} result={result[0]}{state}{path} elapsed={time.monotonic() - started:.1f}s', flush=True)
                return result
            time.sleep(.2)
        raise AdapterError(f'UI driver timed out for {action}; action outcome unknown')

    def probe(self, target):
        result, _, _, _, _ = self.invoke('probe-' + target, self.app)
        if result == 0:
            return True
        if result == 20:
            return False
        raise AdapterError('UI inspection ambiguous: ' + target)

    def action(self, target):
        if not self.try_action(target):
            raise AdapterError('UI action failed: ' + target)

    def try_action(self, target):
        """Wait for a control without sending a click until it is unique."""
        result, _, _, _, _ = self.invoke(target, self.app)
        if result == 20:
            return False
        if result != 0:
            raise AdapterError('UI action failed: ' + target)
        return True

    def state(self):
        result, _, _, _, flags = self.invoke('state', self.app)
        if result != 0 or flags & ~255:
            raise AdapterError('UI state inspection incomplete or ambiguous')
        return flags

    def wait(self, predicate):
        deadline = time.monotonic() + self.timeout
        while time.monotonic() < deadline:
            self.check()
            if predicate():
                return True
            time.sleep(1)
        raise AdapterError('expected UI state timed out')

    def wait_for_saved(self, settings, predicate):
        deadline = time.monotonic() + self.timeout
        while time.monotonic() < deadline:
            self.check()
            values = settings.read()
            if values is not None and predicate(values):
                return values
            time.sleep(1)
        raise AdapterError('saved settings did not reach the expected state')

    def prepare_destinations(self, output, temp):
        if output != 'D:/Downloads' or temp != 'E:/StreamFab':
            return False  # The current driver intentionally supports only these tested paths.
        for drive, target in (('d:', '/output'), ('e:', '/temp')):
            link = self.prefix / 'dosdevices' / drive
            if not link.is_symlink() or os.readlink(link) != target:
                return False
        return all(Path(path).is_dir() and os.access(path, os.W_OK)
                   for path in ('/output/Downloads', '/temp/StreamFab'))

    def open_storage(self):
        def step(number):
            callback = getattr(self, 'progress', None)
            if callback is not None:
                callback(number)

        def app_ready():
            result, hwnd, count, _, _ = self.invoke('find-app')
            if result == 0 and count == 1:
                self.app = str(hwnd)
                return True
            if result == 24 and count == 0:
                return False
            raise AdapterError('StreamFab main window ambiguous')
        self.wait(app_ready)
        result, _, _, major, _ = self.invoke('version', self.app)
        if result != 0:
            raise AdapterError('could not read the installed StreamFab version')
        self.installed_major = major
        if major != 7:
            raise AdapterError('installed StreamFab major version has not been tested')
        overall_deadline = time.monotonic() + 600
        deadline = min(overall_deadline, time.monotonic() + self.timeout)
        while time.monotonic() < deadline:
            self.check()
            flags = self.state()
            # First-run prompts take priority even if a main window is visible.
            if flags & 1:
                self.action('trial')
                self.wait(lambda: not self.probe('trial'))
                deadline = min(overall_deadline, time.monotonic() + self.timeout)
                continue
            if flags & 2:
                self.action('license')
                self.wait(lambda: not self.probe('license'))
                deadline = min(overall_deadline, time.monotonic() + self.timeout)
                continue
            if flags & 128:  # Main window is visible and enabled.
                if flags & 4:
                    step(3)
                    self.action('news')
                    self.wait(lambda: not self.probe('news'))
                    deadline = min(overall_deadline, time.monotonic() + self.timeout)
                    continue
                if flags & 8:
                    return True
                if flags & 16:
                    step(5)
                    self.action('storage')
                    return self.wait(lambda: self.probe('temp'))
                if flags & 32:
                    step(4)
                    self.action('settings')
                    step(5)
                    self.wait(lambda: self.try_action('storage'))
                    return self.wait(lambda: self.probe('temp'))
                if flags & 64:
                    step(3)
                    self.dismiss_optional_news()
                    if (os.environ.get('STREAMFAB_RECOVERY_CONTROLS', '1') == '1' and
                            os.environ.get('STREAMFAB_VIRTUAL_DESKTOP', '1') == '1'):
                        try:
                            subprocess.Popen(['/usr/local/bin/streamfab-control', 'watch'],
                                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                             start_new_session=True)
                        except OSError:
                            print('Storage setup: tray controller could not start', flush=True)
                    step(4)
                    self.action('account')
                    self.wait(lambda: self.try_action('settings'))
                    step(5)
                    self.wait(lambda: self.try_action('storage'))
                    return self.wait(lambda: self.probe('temp'))
            time.sleep(1)
        raise AdapterError('StreamFab setup screens did not become ready')

    def page_is_clean(self):
        self.check()
        combined = getattr(self, 'clean_scan', None)
        self.clean_scan = None
        if combined is not None and getattr(self, 'input_locked', lambda: False)():
            print(f'Storage setup: clean-page combined-scan clean={int(combined)}', flush=True)
            return combined
        return not self.probe('save')

    def select_directory(self, key, value):
        targets = {'DVDFabTmpDir': ('temp', 'select-temp', 'E:/StreamFab'),
                   'DRMDownloaderOutputPath': ('output', 'select-output', 'D:/Downloads')}
        if key not in targets or value != targets[key][2] or self.probe('picker'):
            return False
        button, choose, _ = targets[key]
        self.action(button)
        self.wait(lambda: self.probe('picker'))
        self.action(choose)
        # Both selections are verified together against saved settings after
        # Save. A full accessibility scan after each picker adds substantial
        # delay without proving which directory the application accepted.
        return self.wait(lambda: not self.probe('picker'))

    def save_changes(self):
        # The action itself requires one uniquely identified Save control.
        # Retry only while it is absent; never send a second click.
        self.wait(lambda: self.try_action('save'))
        return self.wait(lambda: not self.probe('save'))

    def toggle_folder_opening(self):
        self.action('disable-folder')
        # save_changes waits for the pending Save control; the saved INI is
        # then checked for false. Never retry a checkbox click blindly.
        return True

    def dismiss_optional_news(self):
        # News can appear after the initial startup screen was inspected.
        # This inexpensive same-process, exact-title search never clicks UI.
        if self.try_action('news'):
            self.wait(lambda: not self.probe('news'))
        return True

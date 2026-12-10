import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('v6_adapter', Path('rootfs/storage-v6-adapter.py'))
adapter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(adapter)


class TrayTests(unittest.TestCase):
    def test_launch_once_in_watch_mode(self):
        calls = []
        watcher = adapter.TrayWatcher(lambda: False, environ={}, popen=lambda *a, **kw: calls.append((a, kw)))
        self.assertTrue(watcher.start_tray_watch())
        self.assertFalse(watcher.start_tray_watch())
        self.assertEqual(len(calls), 1)
        self.assertEqual(calls[0][0][0], ['/usr/local/bin/streamfab-control', 'watch'])
        self.assertTrue(calls[0][1]['start_new_session'])

    def test_respects_disabled_controls_and_cancellation(self):
        calls = []
        for env, cancelled in [({'STREAMFAB_RECOVERY_CONTROLS': '0'}, False),
                               ({'STREAMFAB_VIRTUAL_DESKTOP': '0'}, False), ({}, True)]:
            watcher = adapter.TrayWatcher(lambda: cancelled, environ=env, popen=lambda *a, **kw: calls.append(a))
            self.assertFalse(watcher.start_tray_watch())
        self.assertEqual(calls, [])

    def test_launcher_failure_is_reported_and_retryable(self):
        def fail(*args, **kwargs):
            raise OSError('failed')
        watcher = adapter.TrayWatcher(lambda: False, environ={}, popen=fail)
        self.assertFalse(watcher.start_tray_watch())
        self.assertFalse(watcher.started)


class SettingsTests(unittest.TestCase):
    class Base:
        cancelled = staticmethod(lambda: False)
        def check(self): pass
        def wait(self, predicate):
            for _ in range(4):
                if predicate(): return True
            raise RuntimeError('timed out')

    class Navigator:
        def open_settings(self): return '0x1234'
        def settings_closed(self, handle): return handle == '0x1234'

    def test_picker_selection_is_ordered_and_closes(self):
        ui = adapter.WineUI(self.Base(), self.Navigator())
        self.assertTrue(ui.open_storage())
        actions = []
        picker = iter([20, 0, 20])
        def invoke(action):
            actions.append(action)
            return next(picker) if action == 'probe-picker' else 0
        ui.invoke_settings = invoke
        self.assertTrue(ui.select_directory('DVDFabTmpDir', 'E:/StreamFab'))
        self.assertEqual(actions, ['probe-picker', 'temp', 'probe-picker',
                                   'select-temp', 'probe-picker'])

    def test_cancel_and_save_require_the_dialog_to_close(self):
        ui = adapter.WineUI(self.Base(), self.Navigator())
        ui.open_storage()
        actions = []
        ui.invoke_settings = lambda action: actions.append(action) or 0
        self.assertTrue(ui.discard_unchanged_settings())
        self.assertIsNone(ui.settings_window)
        ui.open_storage()
        self.assertTrue(ui.save_changes())
        self.assertEqual(actions, ['cancel', 'ok'])

    def test_ambiguous_picker_stops_without_clicking(self):
        ui = adapter.WineUI(self.Base(), self.Navigator())
        ui.open_storage()
        actions = []
        ui.invoke_settings = lambda action: actions.append(action) or 21
        with self.assertRaises(RuntimeError):
            ui.select_directory('DVDFabTmpDir', 'E:/StreamFab')
        self.assertEqual(actions, ['probe-picker'])


class NavigationTests(unittest.TestCase):
    def test_prompt_sequence_and_independent_updater(self):
        def w(handle, kind='app', owner=None, settings=False):
            return dict(handle=handle, kind=kind, owner=owner, enabled=True,
                        settings=settings, pid=1, rect=(0, 0, 20, 20))
        class Bridge:
            def __init__(self): self.phase = 0; self.actions = []
            def windows(self):
                return ([w('update', 'updater')], [w('welcome')],
                        [w('license', owner='hidden')], [w('main')],
                        [w('settings', owner='main', settings=True)])[self.phase]
            def prompt(self, action, handle):
                self.actions.append((action, handle))
                if action == 'try' and self.phase == 3: return 20
                return 0
            def wait_closed(self, handle): self.phase += 1
            def open_settings_menu(self, handle): self.phase += 1
        b = Bridge()
        navigation = adapter.Navigation(b, lambda: False)
        navigation.start_tray_watch = lambda: b.actions.append(('tray', str(b.phase)))
        self.assertEqual(navigation.open_settings(), 'settings')
        self.assertEqual(b.actions, [('cancel-updater', 'update'), ('try', 'welcome'),
                                     ('tray', '2'), ('start', 'license'),
                                     ('try', 'main'), ('tray', '3')])

    def test_ambiguous_updater_stops_without_action(self):
        class Bridge:
            def windows(self):
                return [dict(kind='updater', enabled=True), dict(kind='updater', enabled=True)]
            def prompt(self, *args): raise AssertionError('must not click')
        with self.assertRaises(RuntimeError):
            adapter.Navigation(Bridge(), lambda: False).open_settings()

    def test_obscured_updater_stops_after_bounded_retries(self):
        class Bridge:
            def __init__(self): self.attempts = 0
            def windows(self):
                return [dict(handle='updater', kind='updater', enabled=True)]
            def prompt(self, action, handle):
                self.attempts += 1
                return 8
        bridge = Bridge()
        with patch.object(adapter.time, 'sleep'):
            with self.assertRaisesRegex(RuntimeError, 'updater remains obscured'):
                adapter.Navigation(bridge, lambda: False).open_settings()
        self.assertEqual(bridge.attempts, 3)

    def test_existing_settings_is_not_treated_as_fresh(self):
        class Bridge:
            def windows(self):
                return [dict(handle='0x2', kind='app', enabled=True,
                             owner='0x1', settings=True)]
        with self.assertRaisesRegex(RuntimeError, 'already open'):
            adapter.Navigation(Bridge(), lambda: False).open_settings()

    def test_unready_window_is_rediscovered_without_click(self):
        class Bridge:
            def __init__(self): self.attempts = []
            def windows(self):
                return [dict(handle='0x1', kind='app', enabled=True, owner=None,
                             settings=False, pid=1, rect=(0, 0, 20, 20))]
            def prompt(self, action, handle):
                self.attempts.append(action)
                return 4
        bridge = Bridge()
        with patch.object(adapter.time, 'sleep'), patch.object(adapter.time, 'monotonic', side_effect=[0, 0, 601]):
            with self.assertRaisesRegex(RuntimeError, 'did not become ready'):
                adapter.Navigation(bridge, lambda: False).open_settings()
        self.assertEqual(bridge.attempts, ['try'])

    def test_occluded_welcome_is_rediscovered_but_unknown_outcome_is_not_retried(self):
        class Bridge:
            def __init__(self, outcome): self.actions = []; self.outcome = outcome
            def windows(self):
                return [dict(handle='0x1', kind='app', enabled=True, owner=None,
                             settings=False, pid=1, rect=(0, 0, 20, 20))]
            def prompt(self, action, handle):
                self.actions.append(action)
                return self.outcome
        with patch.object(adapter.time, 'sleep'), patch.object(adapter.time, 'monotonic', side_effect=[0, 0, 601]):
            bridge = Bridge(8)
            with self.assertRaisesRegex(RuntimeError, 'did not become ready'):
                adapter.Navigation(bridge, lambda: False).open_settings()
            self.assertEqual(bridge.actions, ['try'])
        bridge = Bridge(9)
        with self.assertRaisesRegex(RuntimeError, 'could not be dismissed'):
            adapter.Navigation(bridge, lambda: False).open_settings()
        self.assertEqual(bridge.actions, ['try'])

    def test_discovery_normalizes_handles_and_rejects_bad_reports(self):
        class Base:
            cancelled = staticmethod(lambda: False)
        bridge = adapter.Bridge(Base())
        bridge._new_report = lambda name: name
        bridge._path = lambda report: report
        bridge._launch = lambda *args: None
        bridge._read_report = lambda *args, **kw: (
            'window=00000000000000F8 kind=app pid=588 enabled=1 '
            'owner=00000000000000AB settings=0 rect=1,2,3,4\ncomplete\n')
        result = bridge.windows()
        self.assertEqual(result[0]['handle'], '0xf8')
        self.assertEqual(result[0]['owner'], '0xab')
        self.assertEqual(result[0]['rect'], (1, 2, 3, 4))
        bridge._read_report = lambda *args, **kw: 'bad report\ncomplete\n'
        with self.assertRaises(RuntimeError): bridge.windows()


if __name__ == '__main__':
    unittest.main()

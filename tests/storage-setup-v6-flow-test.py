import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('v6_flow', Path('rootfs/storage-setup-v6-flow.py'))
flow = importlib.util.module_from_spec(spec)
spec.loader.exec_module(flow)


class Fixture:
    def __init__(self, checked=True):
        self.values = {'DVDFabTmpDir': 'C:/users/app/Documents/DVDFab/StreamFab/Temp',
                       'DRMDownloaderOutputPath': 'C:/users/app/Documents/DVDFab/StreamFab/Output',
                       'OpenFolderAfterFinish': ''}
        self.pending = dict(self.values)
        self.checked = checked
        self.events = []

    def read(self): return dict(self.values)
    def prepare_destinations(self, output, temp): return (output, temp) == ('D:/Downloads', 'E:/StreamFab')
    def open_storage(self): self.events.append('open'); return True
    def start_tray_watch(self): self.events.append('tray-watch')
    def discard_unchanged_settings(self): self.events.append('discard'); return True
    def select_directory(self, key, value): self.events.append(key); self.pending[key] = value; return True
    def toggle_folder_opening(self): self.events.append('toggle'); self.checked = not self.checked; return True
    def save_changes(self):
        self.events.append('save')
        self.pending['OpenFolderAfterFinish'] = str(self.checked).lower()
        self.values = dict(self.pending)
        return True
    def wait_for_saved(self, settings, predicate):
        values = settings.read()
        return values if predicate(values) else None


class FlowTests(unittest.TestCase):
    def test_default_checked_is_configured_and_saved_once(self):
        f = Fixture()
        self.assertTrue(flow.run(f, f, first_install=True))
        self.assertEqual(f.events, ['open', 'tray-watch', 'DVDFabTmpDir', 'DRMDownloaderOutputPath', 'toggle', 'save'])
        self.assertEqual(f.values['OpenFolderAfterFinish'], 'false')

    def test_unknown_initial_checkbox_state_is_corrected_after_verification(self):
        f = Fixture(checked=False)
        self.assertTrue(flow.run(f, f, first_install=True))
        self.assertEqual(f.events.count('save'), 2)
        self.assertEqual(f.values['OpenFolderAfterFinish'], 'false')

    def test_unrecognized_existing_folder_stops_before_modification(self):
        f = Fixture()
        f.values['DVDFabTmpDir'] = 'E:/ExistingUserFolder'
        with self.assertRaises(flow.SetupError):
            flow.run(f, f, first_install=True)
        self.assertEqual(f.events, ['open', 'tray-watch'])

    def test_cancellation_stops_before_opening(self):
        f = Fixture()
        with self.assertRaises(flow.SetupError):
            flow.run(f, f, first_install=True, cancelled=lambda: True)
        self.assertEqual(f.events, [])

    def test_cancellation_after_tray_start_stops_before_folder_actions(self):
        f = Fixture()
        with self.assertRaises(flow.SetupError):
            flow.run(f, f, first_install=True,
                     cancelled=lambda: 'tray-watch' in f.events)
        self.assertEqual(f.events, ['open', 'tray-watch'])

    def test_already_configured_closes_without_saving(self):
        f = Fixture(checked=False)
        f.values = {'DVDFabTmpDir': 'E:/StreamFab',
                    'DRMDownloaderOutputPath': 'D:/Downloads',
                    'OpenFolderAfterFinish': 'false'}
        f.pending = dict(f.values)
        self.assertTrue(flow.run(f, f, first_install=True))
        self.assertEqual(f.events, ['open', 'tray-watch', 'discard'])

    def test_failed_saved_verification_does_not_succeed(self):
        f = Fixture()
        f.wait_for_saved = lambda settings, predicate: None
        with self.assertRaises(flow.SetupError):
            flow.run(f, f, first_install=True)


if __name__ == '__main__':
    unittest.main()

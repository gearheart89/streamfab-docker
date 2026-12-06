import importlib.util
import unittest
from pathlib import Path

path = Path(__file__).resolve().parents[1] / 'rootfs/storage-setup-flow.py'
spec = importlib.util.spec_from_file_location('storage_flow', path)
flow = importlib.util.module_from_spec(spec)
spec.loader.exec_module(flow)


class FakeSettings:
    def __init__(self):
        self.saved = {
            'DVDFabTmpDir': 'C:/users/app/Documents/DVDFab/StreamFab/Temp',
            'DRMDownloaderOutputPath': 'C:/users/app/Documents/DVDFab/StreamFab/Output',
        }
    def read(self):
        return self.saved.copy()


class FakeUI:
    def __init__(self, settings):
        self.settings = settings
        self.pending = {}
        self.actions = []
        self.clean = True
        self.box_checked = settings.saved.get('OpenFolderAfterFinish', 'true').lower() != 'false'
    def prepare_destinations(self, output, temp): return True
    def open_storage(self): return True
    def page_is_clean(self): return self.clean
    def wait_for_saved(self, settings, predicate):
        values = settings.read()
        return values if predicate(values) else None
    def select_directory(self, key, value):
        self.actions.append(key)
        self.pending[key] = value
        return True
    def save_changes(self):
        self.actions.append('save')
        self.settings.saved.update(self.pending)
        self.settings.saved.setdefault('OpenFolderAfterFinish', 'true')
        self.pending.clear()
        return True
    def toggle_folder_opening(self):
        self.actions.append('toggle')
        self.box_checked = not self.box_checked
        self.pending['OpenFolderAfterFinish'] = 'true' if self.box_checked else 'false'
        return True


class FlowTests(unittest.TestCase):
    def test_fresh_setup_saves_folders_and_checkbox_together(self):
        settings = FakeSettings()
        ui = FakeUI(settings)
        steps = []
        self.assertTrue(flow.run(ui, settings, first_install=True, progress=steps.append))
        self.assertEqual(steps, [1, 2, 6, 7, 8, 9, 10, 12])
        self.assertEqual(ui.actions, ['DVDFabTmpDir', 'DRMDownloaderOutputPath', 'toggle', 'save'])
        self.assertEqual(settings.saved['OpenFolderAfterFinish'], 'false')

    def test_existing_install_never_changes_settings(self):
        settings = FakeSettings()
        ui = FakeUI(settings)
        with self.assertRaises(flow.SetupError): flow.run(ui, settings, first_install=False)
        self.assertEqual(ui.actions, [])

    def test_unknown_checkbox_never_blindly_toggles(self):
        settings = FakeSettings()
        settings.saved.update(DVDFabTmpDir='E:/StreamFab', DRMDownloaderOutputPath='D:/Downloads',
                              OpenFolderAfterFinish='unexpected')
        ui = FakeUI(settings)
        with self.assertRaises(flow.SetupError): flow.run(ui, settings, first_install=True)
        self.assertNotIn('toggle', ui.actions)

    def test_missing_key_with_unchecked_box_is_corrected_once(self):
        settings = FakeSettings()
        ui = FakeUI(settings)
        ui.box_checked = False
        self.assertTrue(flow.run(ui, settings, first_install=True))
        self.assertEqual(ui.actions, ['DVDFabTmpDir', 'DRMDownloaderOutputPath', 'toggle', 'save', 'toggle', 'save'])
        self.assertEqual(settings.saved['OpenFolderAfterFinish'], 'false')

    def test_already_disabled_box_is_not_toggled(self):
        settings = FakeSettings()
        settings.saved['OpenFolderAfterFinish'] = 'false'
        ui = FakeUI(settings)
        self.assertTrue(flow.run(ui, settings, first_install=True))
        self.assertEqual(ui.actions, ['DVDFabTmpDir', 'DRMDownloaderOutputPath', 'save'])

    def test_failed_checkbox_correction_never_retries_indefinitely(self):
        settings = FakeSettings()
        ui = FakeUI(settings)
        def stuck_toggle():
            ui.actions.append('toggle')
            ui.pending['OpenFolderAfterFinish'] = 'true'
            return True
        ui.toggle_folder_opening = stuck_toggle
        with self.assertRaises(flow.SetupError):
            flow.run(ui, settings, first_install=True)
        self.assertEqual(ui.actions.count('toggle'), 2)
        self.assertEqual(ui.actions.count('save'), 2)

    def test_stale_saved_checkbox_does_not_trigger_early_correction(self):
        settings = FakeSettings()
        settings.saved.update(DVDFabTmpDir='E:/StreamFab', DRMDownloaderOutputPath='D:/Downloads',
                              OpenFolderAfterFinish='true')
        ui = FakeUI(settings)
        ui.save_changes = lambda: True  # UI accepted Save, but the file is still unchanged.
        with self.assertRaises(flow.SetupError):
            flow.run(ui, settings, first_install=True)
        self.assertEqual(ui.actions.count('toggle'), 1)

    def test_unrecognized_saved_checkbox_stops_before_changes(self):
        settings = FakeSettings()
        settings.saved['OpenFolderAfterFinish'] = 'unknown-value'
        ui = FakeUI(settings)
        with self.assertRaises(flow.SetupError):
            flow.run(ui, settings, first_install=True)
        self.assertEqual(ui.actions, [])

    def test_dirty_page_never_changes_settings(self):
        settings = FakeSettings()
        ui = FakeUI(settings)
        ui.clean = False
        steps = []
        with self.assertRaises(flow.SetupError): flow.run(ui, settings, first_install=True, progress=steps.append)
        self.assertEqual(steps, [1, 2, 6])
        self.assertEqual(ui.actions, [])

    def test_failed_folder_save_cannot_report_success(self):
        settings = FakeSettings()
        ui = FakeUI(settings)
        ui.save_changes = lambda: False
        with self.assertRaises(flow.SetupError): flow.run(ui, settings, first_install=True)
        self.assertEqual(ui.actions.count('toggle'), 1)

    def test_wrong_saved_output_cannot_report_success(self):
        settings = FakeSettings()
        ui = FakeUI(settings)
        def wrong_save():
            settings.saved.update(DVDFabTmpDir='E:/StreamFab',
                                  DRMDownloaderOutputPath='C:/Wrong',
                                  OpenFolderAfterFinish='true')
            return True
        ui.save_changes = wrong_save
        with self.assertRaises(flow.SetupError): flow.run(ui, settings, first_install=True)
        self.assertEqual(ui.actions.count('toggle'), 1)

    def test_cancel_before_save_does_not_commit_pending_edits(self):
        settings = FakeSettings()
        ui = FakeUI(settings)
        with self.assertRaises(flow.SetupError):
            flow.run(ui, settings, first_install=True,
                     cancelled=lambda: len(ui.actions) >= 2)
        self.assertEqual(ui.actions, ['DVDFabTmpDir', 'DRMDownloaderOutputPath'])
        self.assertEqual(settings.saved['DVDFabTmpDir'], 'C:/users/app/Documents/DVDFab/StreamFab/Temp')

    def test_custom_existing_path_is_preserved(self):
        settings = FakeSettings()
        settings.saved['DRMDownloaderOutputPath'] = 'D:/My Existing Folder'
        ui = FakeUI(settings)
        with self.assertRaises(flow.SetupError): flow.run(ui, settings, first_install=True)
        self.assertEqual(ui.actions, [])


if __name__ == '__main__': unittest.main()

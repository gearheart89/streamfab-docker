"""Exercise the restart gate without changing a real Wine prefix."""
import importlib.util
import io
import os
import unittest
from pathlib import Path
from unittest.mock import patch

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('postinstall_gate', root / 'rootfs/postinstall-restart.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
verifier = root / 'rootfs/storage-setup-verify.py'


class RestartGateTest(unittest.TestCase):
    def test_restart_readiness_is_independent_of_ram_option(self):
        for setting in ('true', 'false'):
            with self.subTest(setting=setting), \
                 patch.dict(os.environ, {'STREAMFAB_RAM_PATCH': setting}), \
                 patch.object(module, 'installed_app_running', return_value=True), \
                 patch.object(module, 'storage_setup_completed', return_value=True):
                self.assertTrue(module.restart_ready(Path('unused')))
            with self.subTest(setting=setting, setup='incomplete'), \
                 patch.dict(os.environ, {'STREAMFAB_RAM_PATCH': setting}), \
                 patch.object(module, 'installed_app_running', return_value=True), \
                 patch.object(module, 'storage_setup_completed', return_value=False):
                self.assertFalse(module.restart_ready(Path('unused')))

    def test_gate_requires_all_three_values(self):
        good = ('[General]\nDVDFabTmpDir=E:/StreamFab\n'
                'DRMDownloaderOutputPath=D:/Downloads\nOpenFolderAfterFinish=false\n')
        for contents, expected in (
            (good, True),
            (good.replace('false', 'true'), False),
            (good.replace('E:/StreamFab', 'C:/Temp'), False),
            (good.replace('D:/Downloads', 'C:/Output'), False),
            (good.replace('OpenFolderAfterFinish=false\n', ''), False),
        ):
            with self.subTest(contents=contents), patch.object(Path, 'open', return_value=io.StringIO(contents)):
                self.assertEqual(module.storage_setup_verified(Path('unused'), verifier), expected)

    def test_missing_verifier_fails_closed(self):
        self.assertFalse(module.storage_setup_verified(Path('unused'), root / 'does-not-exist.py'))

    def test_gate_requires_current_setup_completion_marker(self):
        with patch.dict(os.environ, {}, clear=True), patch.object(module, 'storage_setup_verified', return_value=True):
            self.assertFalse(module.storage_setup_completed(Path('unused')))
        with patch.dict(os.environ, {'STREAMFAB_SETUP_SESSION': '/tmp/session'}), \
             patch.object(Path, 'read_text', return_value='verified\n'), \
             patch.object(module, 'storage_setup_verified', return_value=True):
            self.assertTrue(module.storage_setup_completed(Path('unused')))
        with patch.dict(os.environ, {'STREAMFAB_SETUP_SESSION': '/tmp/session'}), \
             patch.object(Path, 'read_text', return_value='verified\n'), \
             patch.object(module, 'storage_setup_verified', return_value=False):
            self.assertFalse(module.storage_setup_completed(Path('unused')))
        with patch.dict(os.environ, {'STREAMFAB_SETUP_SESSION': '/tmp/session'}), \
             patch.object(Path, 'exists', return_value=True), \
             patch.object(Path, 'read_text', return_value='verified\n'), \
             patch.object(module, 'storage_setup_verified', return_value=True):
            self.assertFalse(module.storage_setup_completed(Path('unused')))


if __name__ == '__main__':
    unittest.main()

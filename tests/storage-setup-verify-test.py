import importlib.util
import io
import unittest
from pathlib import Path
from unittest.mock import patch

module_path = Path(__file__).resolve().parents[1] / 'rootfs' / 'storage-setup-verify.py'
spec = importlib.util.spec_from_file_location('storage_verify', module_path)
verify_module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(verify_module)


class StorageVerifyTest(unittest.TestCase):
    def test_saved_values_and_failure_cases(self):
        with patch.object(Path, 'open') as open_file:
            ini = Path('test.ini')
            def check(contents):
                open_file.side_effect = lambda *args, **kwargs: io.StringIO(contents)
                return verify_module.verify(ini, 'D:/Downloads', 'E:/StreamFab')[0]
            good = '[General]\nDRMDownloaderOutputPath=D:/Downloads\nDVDFabTmpDir=E:/StreamFab\nOpenFolderAfterFinish=false\n'
            self.assertTrue(check(good))
            self.assertFalse(check(good.replace('OpenFolderAfterFinish=false', 'OpenFolderAfterFinish=true')))
            self.assertFalse(check(good.replace('OpenFolderAfterFinish=false\n', '')))
            self.assertFalse(check(good.replace('D:/Downloads', 'C:/Downloads')))
            self.assertFalse(check(good.replace('E:/StreamFab', 'E:/Other')))
            self.assertFalse(check(good + 'DVDFabTmpDir=E:/Other\n'))
            self.assertFalse(check(good.replace('D:/Downloads', 'D:/Other/../Downloads')))
            self.assertFalse(verify_module.verify(ini, 'D:/', 'E:/StreamFab')[0])
            alternate = good.replace('D:/Downloads', 'D:/My Videos').replace('E:/StreamFab', 'E:/Work')
            open_file.side_effect = lambda *args, **kwargs: io.StringIO(alternate)
            self.assertTrue(verify_module.verify(ini, 'D:/Downloads', 'E:/StreamFab',
                                                 require_option=False, allow_other_folders=True)[0])


if __name__ == '__main__':
    unittest.main()

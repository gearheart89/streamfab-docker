import importlib.util
import unittest
from pathlib import Path
from unittest.mock import Mock

path = Path(__file__).resolve().parents[1] / 'rootfs/storage-ui-adapter.py'
spec = importlib.util.spec_from_file_location('storage_adapter', path)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class AdapterTests(unittest.TestCase):
    def setUp(self):
        self.ui = module.WineUI.__new__(module.WineUI)
        self.ui.app = '123'
        self.ui.invoke = Mock()

    def test_probe_distinguishes_absent_from_inspection_error(self):
        self.ui.invoke.return_value = (0, 0, 0, 0)
        self.assertTrue(self.ui.probe('save'))
        self.ui.invoke.return_value = (20, 0, 0, 0)
        self.assertFalse(self.ui.probe('save'))
        self.ui.invoke.return_value = (6, 0, 0, 0)
        with self.assertRaises(module.AdapterError): self.ui.probe('save')
        self.ui.invoke.return_value = (21, 0, 0, 0)
        with self.assertRaises(module.AdapterError): self.ui.probe('save')

    def test_failed_input_request_fails_closed(self):
        self.ui.invoke.return_value = (30, 0, 0, 0)
        with self.assertRaises(module.AdapterError): self.ui.action('save')

    def test_unsupported_picker_path_does_not_click(self):
        self.assertFalse(self.ui.select_directory('DVDFabTmpDir', 'E:/Other'))
        self.ui.invoke.assert_not_called()


if __name__ == '__main__': unittest.main()

import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('ocr', Path('rootfs/storage-v6-menu-ocr.py'))
ocr = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ocr)
HEADER = 'left\ttop\twidth\theight\tconf\ttext\n'


class MenuOcrTests(unittest.TestCase):
    def test_unique_settings_in_popup(self):
        self.assertEqual(ocr.settings_match(HEADER + '12\t9\t50\t14\t96.3\tSettings\n', 200, 300),
                         (12, 9, 50, 14))

    def test_duplicate_low_confidence_and_outside_crop_fail_closed(self):
        row = '12\t9\t50\t14\t96.3\tSettings\n'
        self.assertIsNone(ocr.settings_match(HEADER + row + row, 200, 300))
        self.assertIsNone(ocr.settings_match(HEADER + '12\t9\t50\t14\t20\tSettings\n', 200, 300))
        self.assertIsNone(ocr.settings_match(HEADER + '190\t9\t50\t14\t96\tSettings\n', 200, 300))

    def test_malformed_or_nonfinite_confidence_fails_closed(self):
        self.assertIsNone(ocr.settings_match(HEADER + 'bad\t9\t50\t14\t96\tSettings\n', 200, 300))
        self.assertIsNone(ocr.settings_match(HEADER + '12\t9\t50\t14\tnan\tSettings\n', 200, 300))


if __name__ == '__main__':
    unittest.main()

import importlib.util
import json
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('notice', Path('rootfs/notice-placement.py'))
notice = importlib.util.module_from_spec(spec)
spec.loader.exec_module(notice)


class NoticePlacementTests(unittest.TestCase):
    def test_returns_to_right_corner_without_reservation(self):
        self.assertEqual(notice.position(1920, 1080, 684, 130), (1212, 36))

    def test_moves_out_of_titlebar_then_popup(self):
        for rect in ((1443, 136, 1567, 156), (1443, 136, 1689, 758)):
            x, y = notice.position(1920, 1080, 684, 130, rect)
            self.assertFalse(notice.overlaps((x, y, x+684, y+130), rect))
            self.assertEqual(x, 1212)

    def test_moves_sideways_if_vertical_space_is_insufficient(self):
        rect = (1400, 0, 1900, 1080)
        x, y = notice.position(1920, 1080, 684, 130, rect)
        self.assertFalse(notice.overlaps((x, y, x+684, y+130), rect))

    def test_no_safe_space_preserves_default_for_independent_guard(self):
        self.assertEqual(notice.position(800, 600, 700, 500, (0, 0, 800, 600)), (76, 36))

    def test_only_live_unexpired_reservations_are_used(self):
        class FakePath:
            data = {}
            def read_text(self, encoding): return json.dumps(self.data)
        path = FakePath()
        path.data = {'pid': 123, 'deadline': 200, 'rect': [10, 20, 30, 40]}
        with patch.object(notice.time, 'monotonic', return_value=100), patch.object(notice.os, 'kill'):
            self.assertEqual(notice.read_avoid(path), (10, 20, 30, 40))
        with patch.object(notice.time, 'monotonic', return_value=201), patch.object(notice.os, 'kill'):
            self.assertIsNone(notice.read_avoid(path))
        with patch.object(notice.time, 'monotonic', return_value=100), patch.object(notice.os, 'kill', side_effect=OSError):
            self.assertIsNone(notice.read_avoid(path))


if __name__ == '__main__':
    unittest.main()

import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('menu', Path('rootfs/storage-v6-menu.py'))
menu = importlib.util.module_from_spec(spec)
spec.loader.exec_module(menu)


class ReservationTests(unittest.TestCase):
    def test_reserves_control_and_popup_then_cleans_up_on_error(self):
        with tempfile.TemporaryDirectory() as temp:
            target = Path(temp) / 'avoid.json'
            real_path = Path
            class Placement:
                @staticmethod
                def read_avoid(path): return None
            with (patch.object(menu, 'Path', side_effect=lambda path: target if path == '/tmp/streamfab-notice-avoid.json' else real_path(path)),
                  patch.object(menu, 'load', return_value=Placement())):
                with self.assertRaisesRegex(RuntimeError, 'example'):
                    with menu.NoticeReservation([(1400, 130, 1600, 160)]) as reservation:
                        self.assertEqual(json.loads(target.read_text())['rect'], [1400, 130, 1600, 160])
                        reservation.include((1470, 150, 1700, 750))
                        self.assertEqual(json.loads(target.read_text())['rect'], [1400, 130, 1700, 750])
                        raise RuntimeError('example')
                self.assertFalse(target.exists())

    def test_refuses_another_live_reservation(self):
        class Placement:
            @staticmethod
            def read_avoid(path): return (1, 2, 3, 4)
        with patch.object(menu, 'load', return_value=Placement()):
            with self.assertRaisesRegex(RuntimeError, 'another setup'):
                with menu.NoticeReservation([(10, 10, 20, 20)]):
                    pass


if __name__ == '__main__':
    unittest.main()

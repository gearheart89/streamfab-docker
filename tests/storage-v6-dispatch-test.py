import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('firstboot', Path('rootfs/storage-setup-firstboot.py'))
firstboot = importlib.util.module_from_spec(spec)
spec.loader.exec_module(firstboot)


class DispatchTests(unittest.TestCase):
    def test_only_version6_with_an_app_window_is_detected(self):
        class Postinstall:
            major = 6
            def read_installed_major(self, *args, **kwargs): return self.major
        class Base:
            def __init__(self, *args): self.closed = False
            def close(self): self.closed = True
        class Adapter: WineUI = Base
        class Bridge:
            windows_result = [{'kind': 'app'}]
            def __init__(self, base): self.base = base
            def windows(self): return self.windows_result
        class V6: pass
        V6.Bridge = Bridge
        modules = {'storage_adapter_probe': Adapter, 'storage_v6_probe': V6}
        p = Postinstall()
        with patch.object(firstboot, 'load', side_effect=lambda name, path: modules[name]):
            self.assertTrue(firstboot.version6_application_visible(Path('/tmp'), 1, p))
            Bridge.windows_result = [{'kind': 'updater'}]
            self.assertFalse(firstboot.version6_application_visible(Path('/tmp'), 1, p))
            p.major = 7
            self.assertFalse(firstboot.version6_application_visible(Path('/tmp'), 1, p))


if __name__ == '__main__':
    unittest.main()

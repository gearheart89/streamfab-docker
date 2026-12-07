import importlib.util
import json
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

path = Path(__file__).resolve().parents[1] / 'rootfs/vnc-input-gate.py'
spec = importlib.util.spec_from_file_location('vnc_gate', path)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class FakeVnc:
    values = {}
    fail_pointer = False
    overrides = ''
    def get(self, name):
        return self.overrides if name == 'AllowOverride' else self.values[name]
    def set(self, name, value):
        if name == 'AcceptPointerEvents' and value == 'off' and self.fail_pointer:
            raise RuntimeError('simulated failure')
        self.values[name] = value
    def close(self):
        pass


class GateTests(unittest.TestCase):
    def setUp(self):
        FakeVnc.values = {name: 'on' for name in module.PARAMS}
        FakeVnc.overrides = ','.join(module.PARAMS)
        FakeVnc.fail_pointer = False

    def test_partial_failure_restores_original_values(self):
        FakeVnc.fail_pointer = True
        with tempfile.TemporaryDirectory() as directory, patch.object(module, 'VncSettings', FakeVnc):
            module.guard(os.getppid(), Path(directory))
            self.assertEqual(FakeVnc.values, {name: 'on' for name in module.PARAMS})
            self.assertTrue((Path(directory) / 'vnc-input-error').exists())
            self.assertTrue((Path(directory) / 'vnc-input-restored').exists())
            self.assertFalse((Path(directory) / 'vnc-input-locked').exists())

    def test_missing_override_never_changes_input(self):
        FakeVnc.overrides = 'AcceptPointerEvents'
        with tempfile.TemporaryDirectory() as directory, patch.object(module, 'VncSettings', FakeVnc):
            module.guard(os.getppid(), Path(directory))
            self.assertEqual(FakeVnc.values, {name: 'on' for name in module.PARAMS})
            self.assertTrue((Path(directory) / 'vnc-input-error').exists())
            self.assertFalse((Path(directory) / 'vnc-input-original.json').exists())

    def test_invalid_snapshot_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory) / 'vnc-input-original.json').write_text(json.dumps({'AcceptKeyEvents': 'on'}))
            with self.assertRaises(RuntimeError):
                module.restore(Path(directory))


if __name__ == '__main__':
    unittest.main()

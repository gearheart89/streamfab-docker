import importlib.util
from pathlib import Path
import tempfile
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('postinstall', 'rootfs/postinstall-restart.py')
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

with tempfile.TemporaryDirectory() as temp:
    proc = Path(temp)
    child = proc / '123'
    child.mkdir()
    cmd = child / 'cmdline'
    for args, expected in [
        (b'C:\\Program Files\\DVDFab\\StreamFab\\StreamFab64.exe\0--installmode\0--runapp\0', True),
        (b'C:\\Program Files\\DVDFab\\StreamFab\\StreamFab64.exe\0--runapp\0', False),
        (b'C:\\Program Files\\DVDFab\\StreamFab\\StreamFab64.exe\0', False),
        (b'C:\\Other.exe\0--installmode\0--runapp\0', False),
    ]:
        cmd.write_bytes(args)
        assert mod.installed_app_running(proc) is expected
    cmd.unlink()
    assert not mod.installed_app_running(proc)
    marker = proc / 'state' / 'postinstall-restart-requested'
    with patch.object(mod.signal, 'SIGUSR1', 10, create=True), patch.object(mod.os, 'kill') as send_signal:
        mod.request_restart(marker, 42)
        assert marker.is_file()
        send_signal.assert_called_once_with(42, mod.signal.SIGUSR1)
        try:
            mod.request_restart(marker, 42)
        except FileExistsError:
            pass
        else:
            raise AssertionError('Existing marker permitted a second restart')
        assert send_signal.call_count == 1
print('Post-install process detection checks passed.')

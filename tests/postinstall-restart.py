import importlib.util
import contextlib
import io
from pathlib import Path
import tempfile
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('postinstall', 'rootfs/postinstall-restart.py')
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

with tempfile.TemporaryDirectory() as temp:
    assert not mod.unsupported_setup_major(6)
    assert not mod.unsupported_setup_major(7)
    assert not mod.unsupported_setup_major(None)
    assert mod.unsupported_setup_major(8)
    proc = Path(temp)
    assert not mod.pending_notice_superseded(temp, False)
    (proc / 'warning').touch()
    assert mod.pending_notice_superseded(temp, False)
    assert not mod.pending_notice_superseded(temp, True)
    assert not mod.pending_notice_superseded(None, False)
    (proc / 'storage-worker').write_text('123', encoding='ascii')
    with patch.object(Path, 'read_bytes', return_value=b'python3\0/opt/streamfab/storage-setup-firstboot.py\0'):
        assert mod.storage_setup_active(temp)
    with patch.object(Path, 'read_bytes', return_value=b'python3\0/other-worker.py\0'):
        assert not mod.storage_setup_active(temp)
    assert not mod.storage_setup_active(None)
    (proc / 'warning').unlink()
    with (patch.object(mod, 'wait_for_pending_deadline', return_value=True),
          patch.dict(mod.os.environ, {'STREAMFAB_SETUP_SESSION': temp}),
          patch.object(mod.os, 'getppid', return_value=42),
          patch.object(mod, 'storage_setup_active', return_value=True),
          patch.object(mod.time, 'sleep', side_effect=lambda _: (proc / 'warning').touch())):
        # A folder failure supersedes the ten-minute warning while setup runs.
        assert mod.pending_notice(42, delay=0) is None
    (proc / 'warning').unlink()
    installed = proc / 'drive_c/Program Files/DVDFab/StreamFab/StreamFab64.exe'
    installed.parent.mkdir(parents=True)
    installed.touch()
    class FakeUI:
        def __init__(self, prefix, canceled): pass
        def invoke(self, action, path):
            assert action == 'file-version' and path.endswith('StreamFab64.exe')
            return (0, 0, 0, 6, 0)
        def close(self): pass
    class FakeLoader:
        def exec_module(self, module): module.WineUI = FakeUI
    class FakeSpec:
        loader = FakeLoader()
    with (patch.object(mod.os, 'getppid', return_value=42),
          patch.object(mod.importlib.util, 'spec_from_file_location', return_value=FakeSpec()),
          patch.object(mod.importlib.util, 'module_from_spec', return_value=type('Module', (), {})())):
        assert mod.read_installed_major(proc, 42, delay=4) == 6
        duplicate = proc / 'drive_c/Program Files/StreamFab/StreamFab64.exe'
        duplicate.parent.mkdir(parents=True)
        duplicate.touch()
        assert mod.read_installed_major(proc, 42, delay=4) is None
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
    cmd.write_bytes(b'C:\\Program Files\\DVDFab\\StreamFab\\QCef.exe\0--type=renderer\0')
    assert [item[0] for item in mod.streamfab_processes(proc)] == [123]
    cmd.write_bytes(b'Z:\\opt\\streamfab\\WineOrderBridge.exe\0')
    assert not mod.streamfab_processes(proc)
    cmd.write_bytes(b'C:\\unrelated\\StreamFab64.exe\0--installmode\0--runapp\0')
    assert not mod.installed_app_running(proc)
    cmd.write_bytes(b'C:\\update\\StreamUpdate.exe\0')
    assert [item[0] for item in mod.streamfab_processes(proc)] == [123]
    maps = child / 'maps'
    cmd.write_bytes(b'\0--installmode\0--runapp\0')
    mapped_exe = proc / 'drive_c/Program Files/DVDFab/StreamFab/StreamFab64.exe'
    maps.write_bytes(b'0000-1000 r-xp 0 00:00 0 ' + str(mapped_exe).encode() + b'\n')
    with patch.dict(mod.os.environ, {'WINEPREFIX': str(proc)}):
        assert mod.installed_app_running(proc)
        cmd.write_bytes(b'\0--runapp\0')
        assert not mod.installed_app_running(proc)
        cmd.write_bytes(b'\0--installmode\0--runapp\0')
        maps.write_bytes(b'0000-1000 r-xp 0 00:00 0 /other/StreamFab64.exe\n')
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
    app = (123, b'c:\\program files\\dvdfab\\streamfab\\streamfab64.exe', [])
    updater = (124, b'c:\\program files\\dvdfab\\streamfab\\streamupdate.exe', [])
    with (patch.object(mod.os, 'pidfd_open', return_value=99, create=True),
          patch.object(mod.os, 'close'),
          patch.object(mod.signal, 'pidfd_send_signal', create=True) as send,
          patch.object(mod.time, 'sleep'),
          patch.object(mod, 'streamfab_processes', side_effect=[[app], [app], [], []])):
        assert mod.stop_streamfab()
        send.assert_called_once_with(99, mod.signal.SIGTERM)
    with (patch.object(mod.os, 'pidfd_open', create=True) as open_pid,
          patch.object(mod.signal, 'pidfd_send_signal', create=True),
          patch.object(mod, 'streamfab_processes', return_value=[updater]),
          contextlib.redirect_stderr(io.StringIO()) as errors):
        assert not mod.stop_streamfab()
        assert 'after Wine session exit was requested' in errors.getvalue()
        open_pid.assert_not_called()
    with (patch.object(mod, 'streamfab_processes', return_value=[updater]),
          patch.object(mod.subprocess, 'run') as run,
          contextlib.redirect_stderr(io.StringIO()) as errors):
        assert not mod.prepare_restart()
        assert 'before Wine session exit' in errors.getvalue()
        run.assert_not_called()
    (proc / 'v6-verified').write_text('verified\n', encoding='ascii')
    with (patch.dict(mod.os.environ, {'STREAMFAB_SETUP_SESSION': str(proc)}),
          patch.object(mod, 'v6_no_updater', return_value=False),
          patch.object(mod.subprocess, 'run') as run):
        assert not mod.prepare_restart()
        run.assert_not_called()
    with (patch.dict(mod.os.environ, {'STREAMFAB_SETUP_SESSION': str(proc)}),
          patch.object(mod, 'v6_no_updater', return_value=True),
          patch.object(mod, 'streamfab_processes', return_value=[]),
          patch.object(mod, 'stop_streamfab', return_value=True),
          patch.object(mod.subprocess, 'run') as run):
        run.return_value.returncode = 0
        assert mod.prepare_restart()
        run.assert_called_once_with(['wineboot', '-e', '-s'], timeout=10, check=False)
    with (patch.dict(mod.os.environ, {'STREAMFAB_SETUP_SESSION': str(proc / 'v7-session')}),
          patch.object(mod, 'streamfab_processes', return_value=[]),
          patch.object(mod, 'stop_streamfab', return_value=True),
          patch.object(mod.subprocess, 'run') as run):
        run.return_value.returncode = 0
        assert mod.prepare_restart()
        run.assert_called_once_with(['wineboot', '-e'], timeout=10, check=False)
    with (patch.object(mod.time, 'monotonic', side_effect=[0, 0, 0, 600]),
          patch.object(mod.time, 'sleep') as sleep,
          patch.object(mod.os, 'getppid', return_value=42)):
        assert mod.wait_for_pending_deadline(42)
        sleep.assert_called_once_with(5)
    with (patch.object(mod.time, 'monotonic', side_effect=[0, 0]),
          patch.object(mod.os, 'getppid', return_value=1)):
        assert not mod.wait_for_pending_deadline(42)
print('Post-install process detection checks passed.')

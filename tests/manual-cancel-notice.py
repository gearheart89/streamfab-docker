#!/usr/bin/env python3
"""Exercise the cancel button without touching a real Wine prefix or PID 1."""
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time

helper = '/tmp/streamfab-notice-test.py'
result = Path('/tmp/streamfab-cancel-test.log')
requested = False


def on_request(_signal, _frame):
    global requested
    requested = True


signal.signal(signal.SIGUSR1, on_request)
with tempfile.TemporaryDirectory(prefix='streamfab-cancel-test-', dir='/tmp') as temp:
    prefix = Path(temp)
    cef = prefix / 'drive_c/Program Files/DVDFab/StreamFab/libcef.dll'
    cef.parent.mkdir(parents=True)
    cef.touch()
    env = os.environ.copy()
    env['WINEPREFIX'] = str(prefix)
    fake = subprocess.Popen([r'C:\Program Files\DVDFab\StreamFab\StreamFab64.exe',
                             '-c', 'import time; time.sleep(90)',
                             '--installmode', '--runapp'], executable=sys.executable)
    watcher = None
    try:
        time.sleep(1)
        watcher = subprocess.Popen([sys.executable, helper, str(os.getpid())], env=env)
        status = watcher.wait(timeout=50)
        marker = prefix / '.streamfab-compat/postinstall-restart-requested'
        if status == 0 and not requested and not marker.exists():
            result.write_text('PASS: canceled; no restart request or persistent marker.\n')
        else:
            result.write_text(f'FAIL: status={status} signal={requested} marker={marker.exists()}\n')
    except Exception as exc:
        result.write_text(f'ERROR: {type(exc).__name__}: {exc}\n')
        raise
    finally:
        if watcher is not None and watcher.poll() is None:
            watcher.terminate()
            watcher.wait(timeout=5)
        if fake.poll() is None:
            fake.terminate()
        fake.wait(timeout=5)

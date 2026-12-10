"""Click the restart notification text and verify the countdown still completes."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
from Xlib import X, display
from Xlib.ext import xtest

session = tempfile.TemporaryDirectory(prefix='restart-notice-test-')
marker = Path(session.name) / 'restart-called'
env = dict(os.environ, WINEPREFIX=session.name)
code = r'''
import os, runpy, sys
from pathlib import Path
module = runpy.run_path('/opt/streamfab/postinstall-restart.py')
g = module['main'].__globals__
g['installed_app_running'] = lambda: True
g['storage_setup_completed'] = lambda prefix: True
g['request_restart'] = lambda marker, parent: Path(sys.argv[2]).write_text('requested')
sys.argv[1] = str(os.getppid())
module['main']()
'''
child = subprocess.Popen([sys.executable, '-c', code, 'parent-placeholder', str(marker)], env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
d = display.Display()
try:
    root = d.screen().root
    deadline = time.monotonic() + 15
    target = None
    while time.monotonic() < deadline and target is None:
        pending = [root]
        while pending:
            w = pending.pop()
            try:
                if w.get_wm_name() == 'StreamFab setup' and w.get_attributes().map_state == X.IsViewable:
                    target = w
                    break
                pending.extend(w.query_tree().children)
            except Exception:
                pass
        if child.poll() is not None: raise AssertionError('Countdown exited before appearing')
        if target is None: time.sleep(.1)
    if target is None: raise AssertionError('Countdown notification not found')
    # Compute client-window position by walking its ancestors to the root.
    x = y = 0
    w = target
    while w.id != root.id:
        g = w.get_geometry(); x += g.x; y += g.y
        w = w.query_tree().parent
    xtest.fake_input(d, X.MotionNotify, x=x+20, y=y+15)
    xtest.fake_input(d, X.ButtonPress, 1)
    xtest.fake_input(d, X.ButtonRelease, 1)
    d.sync()
    time.sleep(2)
    if child.poll() is not None: raise AssertionError('Clicking notification text closed the countdown')
    if child.wait(timeout=40) != 0: raise AssertionError('Countdown process failed')
    if not marker.is_file(): raise AssertionError('Countdown did not request restart')
    print('Restart notification text click did not cancel countdown')
finally:
    d.close()
    if child.poll() is None:
        child.terminate()
        child.wait(timeout=5)
    session.cleanup()

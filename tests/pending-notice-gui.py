"""Exercise the pending notice on the image's real X desktop."""
import os
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from Xlib import X, display
from Xlib.ext import xtest

deadline = time.monotonic() + 30
while True:
    try:
        d = display.Display()
        break
    except Exception:
        if time.monotonic() >= deadline:
            raise
        time.sleep(1)

folder_failure = len(sys.argv) > 1 and sys.argv[1] == 'folder'
session = tempfile.TemporaryDirectory(prefix='notice-session-')
os.environ['STREAMFAB_SETUP_SESSION'] = session.name
notice = subprocess.Popen([sys.executable, '-c',
    'import os,runpy; m=runpy.run_path("/opt/streamfab/postinstall-restart.py"); '
    f'm["pending_notice"](os.getppid(),0,folder_failure={folder_failure})'])
fake = None
avoid_path = Path('/tmp/streamfab-notice-avoid.json')
try:
    root = d.screen().root
    deadline = time.monotonic() + 15
    window = None
    while time.monotonic() < deadline:
        for child in root.query_tree().children:
            if child.get_wm_name() == 'StreamFab setup still pending':
                window = child
                break
        if window is not None:
            break
        if notice.poll() is not None:
            raise AssertionError('Notice exited before appearing')
        time.sleep(.2)
    assert window is not None, 'Pending notice did not appear'
    screen = root.get_geometry()
    deadline = time.monotonic() + 5
    while True:
        geometry = window.get_geometry()
        if geometry.width > 1 and geometry.x >= screen.width - geometry.width - 40 and 0 <= geometry.y <= 50:
            break
        if time.monotonic() >= deadline:
            break
        time.sleep(.1)
    assert geometry.width < screen.width - 48 and geometry.height < screen.height // 3, geometry
    assert geometry.x >= screen.width - geometry.width - 40 and 0 <= geometry.y <= 50, geometry
    # Model an initial desktop placement being lost or overridden.
    window.configure(x=0, y=0)
    d.sync()
    time.sleep(2.5)
    geometry = window.get_geometry()
    assert geometry.x >= screen.width - geometry.width - 40 and geometry.y == 36, geometry
    # A setup control in the notice's usual position must remain unobscured;
    # removing the reservation restores the usual upper-right placement.
    avoid = (screen.width - 400, 0, screen.width, 200)
    avoid_path.write_text(json.dumps({'pid': os.getpid(), 'deadline': time.monotonic() + 30,
                                      'rect': list(avoid), 'token': 'fixture'}), encoding='ascii')
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        geometry = window.get_geometry()
        if (geometry.x >= avoid[2] or geometry.x + geometry.width <= avoid[0] or
                geometry.y >= avoid[3] or geometry.y + geometry.height <= avoid[1]):
            break
        time.sleep(.1)
    else:
        raise AssertionError('Notice remained over reserved controls')
    avoid_path.unlink()
    deadline = time.monotonic() + 5
    while time.monotonic() < deadline:
        geometry = window.get_geometry()
        if geometry.x >= screen.width - geometry.width - 40 and geometry.y == 36:
            break
        time.sleep(.1)
    else:
        raise AssertionError('Notice did not return to its normal position')
    fake = root.create_window(0, 0, screen.width, screen.height, 0, d.screen().root_depth,
                              X.InputOutput, X.CopyFromParent, override_redirect=True)
    fake.map()
    fake.configure(stack_mode=X.Above)
    d.sync()
    time.sleep(2.5)
    order = [w.id for w in root.query_tree().children]
    assert order.index(window.id) > order.index(fake.id), 'Notice was not raised above the desktop'
    if not folder_failure:
        (Path(session.name) / 'warning').touch()
        assert notice.wait(timeout=5) == 0, 'Generic notice did not yield to folder warning'
    else:
        # Click the dismiss button through X11 as a viewer would. The test
        # deliberately does not mark settings verified or change the session.
        geometry = window.get_geometry()
        x = geometry.x + geometry.width - 48
        y = geometry.y + geometry.height - 25
        xtest.fake_input(d, X.MotionNotify, x=x, y=y)
        xtest.fake_input(d, X.ButtonPress, 1)
        xtest.fake_input(d, X.ButtonRelease, 1)
        d.sync()
        assert notice.wait(timeout=5) == 0, 'Dismiss did not close the folder warning'
        assert not (Path(session.name) / 'complete').exists()
    print('Pending notice geometry and stacking checks passed:', 'folder' if folder_failure else 'restart')
finally:
    avoid_path.unlink(missing_ok=True)
    if fake is not None:
        fake.destroy()
    d.close()
    if notice.poll() is None:
        notice.terminate()
        notice.wait(timeout=5)
    session.cleanup()

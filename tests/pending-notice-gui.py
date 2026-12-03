"""Exercise the pending notice on the image's real X desktop."""
import os
import subprocess
import sys
import time
from Xlib import X, display

deadline = time.monotonic() + 30
while True:
    try:
        d = display.Display()
        break
    except Exception:
        if time.monotonic() >= deadline:
            raise
        time.sleep(1)

notice = subprocess.Popen([sys.executable, '-c',
    'import os,runpy; m=runpy.run_path("/opt/streamfab/postinstall-restart.py"); '
    'm["pending_notice"](os.getppid(),0)'])
fake = None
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
    geometry = window.get_geometry()
    assert geometry.width < screen.width // 2 and geometry.height < screen.height // 3, geometry
    assert geometry.x >= screen.width - geometry.width - 40 and 0 <= geometry.y <= 50, geometry
    fake = root.create_window(0, 0, screen.width, screen.height, 0, d.screen().root_depth,
                              X.InputOutput, X.CopyFromParent, override_redirect=True)
    fake.map()
    fake.configure(stack_mode=X.Above)
    d.sync()
    time.sleep(2.5)
    order = [w.id for w in root.query_tree().children]
    assert order.index(window.id) > order.index(fake.id), 'Notice was not raised above the desktop'
    print('Pending notice geometry and stacking checks passed.')
finally:
    if fake is not None:
        fake.destroy()
    d.close()
    notice.terminate()
    notice.wait(timeout=5)

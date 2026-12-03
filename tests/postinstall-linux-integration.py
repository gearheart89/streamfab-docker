"""Run only in an isolated test container: exercise pidfd termination."""
import importlib.util
import subprocess
import sys
import time

spec = importlib.util.spec_from_file_location('postinstall', '/opt/streamfab/postinstall-restart.py')
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

def spawn(name, *args):
    return subprocess.Popen([name, '-c', 'import time; time.sleep(120)', *args],
                            executable=sys.executable)

processes = []
try:
    app = spawn(r'C:\Program Files\DVDFab\StreamFab\StreamFab64.exe', '--installmode', '--runapp')
    processes.append(app)
    browser = spawn(r'C:\Program Files\DVDFab\StreamFab\QCef.exe', '--type=renderer')
    processes.append(browser)
    bridge = spawn(r'Z:\opt\streamfab\WineOrderBridge.exe')
    processes.append(bridge)
    time.sleep(1)
    assert mod.installed_app_running()
    assert mod.stop_streamfab(timeout=15)
    assert app.wait(timeout=5) != 0 and browser.wait(timeout=5) != 0
    assert bridge.poll() is None, 'Wine helper must not be terminated'
    print('Post-install targeted shutdown integration passed.')
finally:
    for process in processes:
        if process.poll() is None:
            process.terminate()
        process.wait(timeout=5)

#!/usr/bin/env python3
"""Supervise nested Wine desktop composition and fall back on failure."""
import os, signal, subprocess, tempfile, time
from Xlib import display, error

stop = False

def shutdown(_signum, _frame):
    global stop
    stop = True

signal.signal(signal.SIGTERM, shutdown)
signal.signal(signal.SIGINT, shutdown)

def desktop(d):
    pending = [d.screen().root]
    while pending:
        window = pending.pop()
        try:
            if window.get_wm_name() == 'StreamFab - Wine Desktop':
                return window
            pending.extend(window.query_tree().children)
        except error.XError:
            pass
    return None

def main():
    d = display.Display()
    while not stop:
        root = desktop(d)
        if root is None:
            time.sleep(1)
            continue
        work = tempfile.mkdtemp(prefix='streamfab-shadow-', dir='/tmp')
        alive = os.path.join(work, 'alive')
        order = os.path.join(work, 'order.txt')
        with open(alive, 'w', encoding='ascii') as f:
            f.write('1')
        env = os.environ.copy()
        env['STREAMFAB_ORDER_DIR'] = 'Z:' + work.replace('/', '\\')
        geometry = root.get_geometry()
        desktop_arg = f'/desktop=StreamFab,{geometry.width}x{geometry.height}'
        bridge = subprocess.Popen(['wine', 'explorer', desktop_arg,
                                   r'Z:\opt\streamfab\WineOrderBridge.exe'], env=env)
        comp = None
        try:
            deadline = time.monotonic() + 30
            while not stop and not os.path.isfile(order) and time.monotonic() < deadline:
                time.sleep(.2)
            if stop or not os.path.isfile(order):
                print('Order bridge did not become ready; using normal desktop.', flush=True)
                return
            env.update(STREAMFAB_NESTED_ROOT=hex(root.id), STREAMFAB_OVERLAY='1',
                       STREAMFAB_ZORDER_FILE=order)
            comp = subprocess.Popen(['/opt/streamfab/nested-compositor'], env=env)
            while not stop and comp.poll() is None:
                try:
                    root.get_attributes()
                    stale = time.time() - os.stat(order).st_mtime > 8
                except (OSError, error.XError):
                    break
                if stale:
                    print('Order bridge stopped responding; restoring normal desktop.', flush=True)
                    break
                time.sleep(1)
        finally:
            if comp is not None and comp.poll() is None:
                comp.terminate()
                try: comp.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    comp.kill(); comp.wait()
            try: os.unlink(alive)
            except FileNotFoundError: pass
            try: bridge.wait(timeout=3)
            except subprocess.TimeoutExpired: pass
            for name in ('order.next', 'order.txt'):
                try: os.unlink(os.path.join(work, name))
                except FileNotFoundError: pass
            try: os.rmdir(work)
            except OSError: pass
        if not stop:
            print('Nested compositor stopped; using normal desktop.', flush=True)
            return
if __name__ == '__main__': main()



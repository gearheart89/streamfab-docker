#!/usr/bin/python3
"""Reachable Linux controls for the Windows application inside Wine's desktop."""
import fcntl
import os
from pathlib import Path
import signal
import subprocess
import time
import tkinter as tk
from tkinter import ttk
from Xlib import X, Xatom, display

HEIGHT = 48
PANEL_READY = Path('/tmp/streamfab-recovery-panel.ready')
CONTROLLER_READY = Path('/tmp/streamfab-controller.ready')
STATUS = Path('/tmp/streamfab-recovery-status')
TRAY_LAYOUT = Path('/tmp/streamfab-tray-layout')
CONTROL = '/usr/local/bin/streamfab-control'


class RecoveryPanel:
    def __init__(self):
        self.lock = open('/tmp/streamfab-recovery-panel.lock', 'w')
        fcntl.flock(self.lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        self.root = tk.Tk(className='StreamFabRecovery')
        self.root.title('StreamFab recovery')
        self.root.overrideredirect(True)
        self.root.attributes('-type', 'dock')
        self.root.attributes('-topmost', True)
        self.root.resizable(False, False)
        self.display = display.Display()
        self.last_size = None
        self.last_tray_width = None
        self.last_resize = None
        self.was_ready = False
        self.stopping = False
        self.last_status = None
        self.status = tk.StringVar(value='Starting desktop controls...')
        self.tray = tk.BooleanVar(value=False)
        style = ttk.Style(self.root)
        style.theme_use('clam')
        style.configure('TFrame', background='#f0f2f5')
        style.configure('TLabel', background='#f0f2f5', foreground='#344054')
        style.configure('TCheckbutton', background='#f0f2f5', foreground='#344054')
        style.configure('TButton', padding=(12, 7))
        frame = ttk.Frame(self.root, padding=(8, 5))
        frame.pack(fill='both', expand=True)
        self.show = ttk.Button(frame, text='Start / Show StreamFab', command=lambda: self.command('show'), takefocus=False)
        self.show.pack(side='left', padx=(0, 8))
        self.recover = ttk.Button(frame, text='Recover Windows', command=lambda: self.command('recover'), takefocus=False)
        self.recover.pack(side='left', padx=(0, 12))
        self.tray_button = ttk.Checkbutton(frame, text='Float tray' if os.environ.get('STREAMFAB_EMBED_TRAY', '1') == '1' else 'Show tray', variable=self.tray, takefocus=False,
                        command=lambda: self.command('tray-on' if self.tray.get() else 'tray-off'))
        self.tray_button.pack(side='left', padx=(0, 16))
        ttk.Label(frame, textvariable=self.status, anchor='w').pack(side='left', fill='x', expand=True)
        self.root.bind_all('<Control-Alt-s>', lambda event: self.command('show'))
        self.root.bind_all('<Control-Alt-Home>', lambda event: self.command('recover'))
        signal.signal(signal.SIGTERM, lambda *_: setattr(self, 'stopping', True))
        signal.signal(signal.SIGINT, lambda *_: setattr(self, 'stopping', True))
        self.root.update_idletasks()
        self.window = self.client_window()
        self.poll()

    def client_window(self):
        window = self.display.create_resource_object('window', self.root.winfo_id())
        for _ in range(5):
            name = window.get_wm_class()
            if name and any('streamfabrecovery' in part.lower() for part in name):
                return window
            parent = window.query_tree().parent
            if parent.id == self.display.screen().root.id:
                return window
            window = parent
        return window

    def command(self, mode, *arguments):
        try:
            subprocess.Popen([CONTROL, mode, *map(str, arguments)], stdin=subprocess.DEVNULL,
                             stdout=subprocess.DEVNULL, close_fds=True)
        except OSError:
            self.status.set('Could not start desktop controls. Check the container log.')

    def installed(self):
        candidates = [os.environ.get('STREAMFAB_EXE', ''),
                      '/config/wine/drive_c/Program Files/DVDFab/StreamFab/StreamFab64.exe',
                      '/config/wine/drive_c/Program Files/StreamFab/StreamFab64.exe']
        return any(path and Path(path).is_file() for path in candidates)

    def poll(self):
        if self.stopping:
            self.root.destroy()
            return
        geometry = self.display.screen().root.get_geometry()
        size = (geometry.width, geometry.height)
        tray_width = 0
        if os.environ.get('STREAMFAB_EMBED_TRAY', '1') == '1':
            try:
                width, height, reserved = map(int, TRAY_LAYOUT.read_text().split())
                age = time.time() - TRAY_LAYOUT.stat().st_mtime
                if (width, height) == size and 0 <= age < 5 and 0 <= reserved <= size[0] // 3:
                    tray_width = reserved
            except (OSError, ValueError):
                pass
        if size != self.last_size or tray_width != self.last_tray_width:
            width, height = size
            # Leave real native pixels/input exposed at the right. The actual
            # Wine tray remains in its own coordinate space: no proxy buttons,
            # input forwarding, icon copies, or cross-toolkit reparenting.
            self.root.geometry(f'{width - tray_width}x{HEIGHT}+0+{max(0, height - HEIGHT)}')
            self.window.change_property(self.display.intern_atom('_NET_WM_STRUT_PARTIAL'), Xatom.CARDINAL, 32,
                                         [0, 0, 0, HEIGHT, 0, 0, 0, 0, 0, 0, 0, width - 1])
            self.window.change_property(self.display.intern_atom('_NET_WM_STRUT'), Xatom.CARDINAL, 32, [0, 0, 0, HEIGHT])
            self.display.flush()
            self.last_size = size
            self.last_tray_width = tray_width
            self.last_resize = None
        heartbeat = PANEL_READY.with_suffix('.tmp')
        heartbeat.write_text(f'{size[0]} {size[1]}\n')
        heartbeat.replace(PANEL_READY)
        # Wine's virtual desktop is unmanaged: EWMH topmost hints alone do not
        # put a dock above it. Raise our own panel, without activating it.
        stacking = self.window
        for _ in range(8):
            parent = stacking.query_tree().parent
            if parent.id == self.display.screen().root.id:
                break
            stacking = parent
        stacking.configure(stack_mode=X.Above)
        self.display.flush()
        try:
            ready = 0 <= time.time() - CONTROLLER_READY.stat().st_mtime < 10
        except FileNotFoundError:
            ready = False
        enabled = ready or self.installed()
        for button in (self.show, self.recover, self.tray_button):
            button.state(['!disabled'] if enabled else ['disabled'])
        if ready:
            desired = (max(320, size[0]), max(288, size[1]))
            if not self.was_ready or self.last_resize != desired:
                self.command('resize', *desired)
                self.last_resize = desired
            try:
                stamp = STATUS.stat().st_mtime_ns
                if stamp != self.last_status:
                    self.status.set(STATUS.read_text(encoding='utf-8')[:512])
                    self.last_status = stamp
            except (FileNotFoundError, UnicodeError):
                pass
        elif self.was_ready:
            self.status.set('Desktop controls are restarting. Start / Show can reopen them.')
        self.was_ready = ready
        self.root.after(1000, self.poll)

    def run(self):
        try:
            self.root.mainloop()
        finally:
            PANEL_READY.unlink(missing_ok=True)
            self.display.close()
            self.lock.close()


if __name__ == '__main__':
    if os.environ.get('STREAMFAB_RECOVERY_CONTROLS', '1') == '1':
        try:
            RecoveryPanel().run()
        except BlockingIOError:
            raise SystemExit(0)

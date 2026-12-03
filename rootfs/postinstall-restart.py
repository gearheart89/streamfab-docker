#!/usr/bin/env python3
"""Offer one controlled restart after the online installer launches StreamFab."""
import os
from pathlib import Path
import signal
import sys
import time


def installed_app_running(proc_root=Path('/proc')):
    # The vendor currently launches the completed application with these
    # installation-only flags. Unknown future handoffs must not trigger a stop.
    for proc in proc_root.iterdir():
        if not proc.name.isdigit():
            continue
        try:
            args = (proc / 'cmdline').read_bytes().split(b'\0')
        except (OSError, PermissionError):
            continue
        if (args and args[0].replace(b'/', b'\\').lower().endswith(b'\\streamfab64.exe')
                and b'--installmode' in args and b'--runapp' in args):
            return True
    return False


def request_restart(marker, parent):
    marker.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(marker, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    with os.fdopen(fd, 'w') as f:
        f.write('One post-install restart requested.\n')
    os.kill(parent, signal.SIGUSR1)


def main():
    parent = int(sys.argv[1])
    prefix = Path(os.environ['WINEPREFIX'])
    marker = prefix / '.streamfab-compat' / 'postinstall-restart-requested'
    cef = prefix / 'drive_c/Program Files/DVDFab/StreamFab/libcef.dll'
    if marker.exists():
        return
    while os.getppid() == parent:
        if cef.is_file() and installed_app_running():
            break
        time.sleep(2)
    else:
        return

    import tkinter as tk
    from Xlib import X, display
    root = tk.Tk()
    root.title('StreamFab setup')
    root.resizable(False, False)
    root.attributes('-topmost', True)
    frame = tk.Frame(root, padx=16, pady=12, bg='#fff7df')
    frame.pack(fill='both', expand=True)
    text = tk.StringVar()
    tk.Label(frame, textvariable=text, bg='#fff7df', justify='left').pack()
    tk.Button(frame, text='Cancel restart', command=root.destroy).pack(pady=(10, 0))
    root.update_idletasks()
    root.geometry(f'+{max(0, root.winfo_screenwidth() - root.winfo_reqwidth() - 24)}+36')
    xdisplay = display.Display()
    remaining = 30

    def tick():
        nonlocal remaining
        if os.getppid() != parent or not installed_app_running():
            root.destroy()
            return
        if remaining == 0:
            try:
                request_restart(marker, parent)
            except (OSError, ProcessLookupError) as exc:
                print(f'Post-install restart was not requested: {exc}', file=sys.stderr)
            root.destroy()
            return
        text.set('StreamFab installation finished. The container will restart\n'
                 f'in {remaining} seconds to finish setup. Save work or cancel.')
        window = xdisplay.create_resource_object('window', root.winfo_id())
        for _ in range(8):
            ancestor = window.query_tree().parent
            if ancestor.id == xdisplay.screen().root.id:
                break
            window = ancestor
        window.configure(stack_mode=X.Above)
        xdisplay.flush()
        remaining -= 1
        root.after(1000, tick)

    tick()
    root.mainloop()
    xdisplay.close()


if __name__ == '__main__':
    main()

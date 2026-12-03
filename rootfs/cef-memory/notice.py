#!/usr/bin/env python3
"""Memory optimization notification and cache-identity monitor."""
import os
import sys
import time


def notify():
    import tkinter as tk
    root = tk.Tk()
    root.title('StreamFab memory notice')
    root.resizable(False, False)
    root.attributes('-topmost', True)
    frame = tk.Frame(root, padx=16, pady=12, bg='#fff7df')
    frame.pack(fill='both', expand=True)
    tk.Label(frame, text='Memory optimization unavailable', bg='#fff7df',
             font=('Arial', 11, 'bold')).pack(anchor='w')
    tk.Label(frame, text='StreamFab may use Wine’s normal loader for new processes.\n'
             'Memory use may be higher. Check the cache or updated version.',
             bg='#fff7df', justify='left', wraplength=380).pack(anchor='w', pady=(6, 10))
    tk.Button(frame, text='Dismiss', command=root.destroy).pack(anchor='e')
    root.update_idletasks()
    root.geometry(f'+{max(0, root.winfo_screenwidth() - root.winfo_reqwidth() - 24)}+36')
    root.mainloop()


def identity(path):
    s = os.stat(path, follow_symlinks=False)
    return (s.st_dev, s.st_ino, s.st_size, s.st_mtime_ns, s.st_ctime_ns)


if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] == '--notify':
        notify()
    else:
        expected = tuple(map(int, os.environ['STREAMFAB_CEF_IDENTITY'].split(':')))
        source, cache = os.environ['STREAMFAB_CEF_SOURCE'], os.environ['STREAMFAB_CEF_CACHE']
        parent = os.getppid()
        while os.getppid() == parent:
            try:
                if identity(source) + identity(cache) != expected:
                    notify()
                    break
            except OSError:
                notify()
                break
            time.sleep(5)

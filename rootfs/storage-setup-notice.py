#!/usr/bin/env python3
"""Display an informational first-install setup notice.

The caller owns this process and must terminate it when setup finishes. This
notice never grabs keyboard or mouse input.
"""
import os
import importlib.util
import sys
import tkinter as tk
from pathlib import Path

from Xlib import X, display


def main():
    spec = importlib.util.spec_from_file_location('notice_placement', Path(__file__).with_name('notice-placement.py'))
    placement = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(placement)
    parent = os.getppid()
    root = tk.Tk()
    root.title('StreamFab setup')
    root.overrideredirect(True)
    root.resizable(False, False)
    root.attributes('-topmost', True)
    frame = tk.Frame(root, padx=16, pady=12, bg='#fff7df')
    frame.pack(fill='both', expand=True)
    tk.Label(frame, bg='#fff7df', justify='left', text=(
        'Automated StreamFab setup is proceeding.\n'
        'Keyboard and mouse input are temporarily disabled.')).pack()
    descriptions = (
        'Checking destinations', 'Preparing StreamFab',
        'Checking News window', 'Opening settings',
        'Opening Downloads and storage', 'Checking saved settings',
        'Selecting temporary folder', 'Selecting download folder',
        'Disabling automatic folder opening', 'Saving changes',
        'Correcting folder opening if needed', 'Verifying saved settings',
        'Finishing setup',
    )
    step_label = tk.StringVar(value=f'Executing step 1 of {len(descriptions)}')
    detail_label = tk.StringVar(value=descriptions[0])
    tk.Label(frame, bg='#fff7df', textvariable=step_label, anchor='w', width=40).pack(pady=(8, 0))
    tk.Label(frame, bg='#fff7df', textvariable=detail_label, anchor='w', width=40).pack()
    progress_path = Path(sys.argv[1]) if len(sys.argv) == 2 else None

    def update_progress():
        if progress_path is not None:
            try:
                step = int(progress_path.read_text(encoding='ascii'))
                if 1 <= step <= len(descriptions):
                    step_label.set(f'Executing step {step} of {len(descriptions)}')
                    detail_label.set(descriptions[step - 1])
            except (OSError, ValueError, UnicodeError):
                pass
        root.after(1000, update_progress)

    root.update_idletasks()
    root.geometry(f'+{max(0, root.winfo_screenwidth() - root.winfo_reqwidth() - 24)}+36')
    xdisplay = display.Display()

    def raise_notice():
        if os.getppid() != parent:
            root.destroy()
            return
        try:
            window = xdisplay.create_resource_object('window', root.winfo_id())
            for _ in range(8):
                ancestor = window.query_tree().parent
                if ancestor.id == xdisplay.screen().root.id:
                    break
                window = ancestor
            screen = xdisplay.screen().root.get_geometry()
            geometry = window.get_geometry()
            avoid = placement.read_avoid()
            x, y = placement.position(screen.width, screen.height, geometry.width, geometry.height, avoid)
            window.configure(x=x, y=y, stack_mode=X.Above)
            xdisplay.flush()
            root.after(200 if avoid else 1000, raise_notice)
        except Exception as exc:
            print('NOTICE_FAILED: ' + type(exc).__name__, file=sys.stderr, flush=True)
            root.destroy()

    try:
        update_progress()
        raise_notice()
        root.mainloop()
    finally:
        xdisplay.close()


if __name__ == '__main__':
    main()

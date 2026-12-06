#!/usr/bin/env python3
"""Display a cancelable first-install setup notice; print CANCEL on request.

The caller owns this process and must terminate it when setup finishes. This
notice never grabs keyboard or mouse input. It is not yet connected to startup.
"""
import os
import sys
import tkinter as tk

from Xlib import X, display


def main():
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
        'Please do not click or type until setup finishes.')).pack()

    def cancel():
        print('CANCEL', flush=True)
        root.destroy()

    tk.Button(frame, text='Cancel automatic setup', command=cancel).pack(pady=(10, 0))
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
            window.configure(stack_mode=X.Above)
            xdisplay.flush()
            root.after(1000, raise_notice)
        except Exception as exc:
            print('NOTICE_FAILED: ' + type(exc).__name__, file=sys.stderr, flush=True)
            root.destroy()

    try:
        raise_notice()
        root.mainloop()
    finally:
        xdisplay.close()


if __name__ == '__main__':
    main()

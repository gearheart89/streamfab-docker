#!/usr/bin/env python3
"""Offer one controlled restart after the online installer launches StreamFab."""
import os
import importlib.util
from pathlib import Path
import signal
import subprocess
import sys
import time


def storage_setup_verified(prefix, verify_path=Path('/opt/streamfab/storage-setup-verify.py'), *, require_option=True, allow_other_folders=False):
    """Fail closed if the saved first-install choices cannot be verified."""
    try:
        spec = importlib.util.spec_from_file_location('streamfab_storage_verify', verify_path)
        if spec is None or spec.loader is None:
            return False
        verifier = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(verifier)
        ini = prefix / 'drive_c/users/app/AppData/Roaming/DVDFab/StreamFab/StreamFab.ini'
        return verifier.verify(ini, 'D:/Downloads', 'E:/StreamFab', require_option=require_option,
                               allow_other_folders=allow_other_folders)[0]
    except (OSError, ImportError, AttributeError, SyntaxError):
        return False


def storage_setup_completed(prefix):
    """Require this boot's successful setup, not just matching old settings."""
    session = os.environ.get('STREAMFAB_SETUP_SESSION')
    if not session:
        return False
    try:
        if (Path(session) / 'cancel').exists():
            return False
        marker = Path(session) / 'complete'
        return marker.read_text(encoding='ascii') == 'verified\n' and storage_setup_verified(prefix)
    except (OSError, UnicodeError):
        return False


def streamfab_processes(proc_root=Path('/proc')):
    """Find installed-app processes, excluding Wine desktop infrastructure."""
    roots = (b'c:\\program files\\dvdfab\\streamfab\\',
             b'c:\\program files\\streamfab\\')
    prefix = Path(os.environ.get('WINEPREFIX', '/config/wine'))
    mapped_apps = (
        (os.fsencode(str(prefix / 'drive_c/Program Files/DVDFab/StreamFab/StreamFab64.exe')),
         b'c:\\program files\\dvdfab\\streamfab\\streamfab64.exe'),
        (os.fsencode(str(prefix / 'drive_c/Program Files/StreamFab/StreamFab64.exe')),
         b'c:\\program files\\streamfab\\streamfab64.exe'),
    )
    found = []
    for proc in proc_root.iterdir():
        if not proc.name.isdigit():
            continue
        try:
            args = (proc / 'cmdline').read_bytes().split(b'\0')
        except (OSError, PermissionError):
            continue
        if not args:
            continue
        exe = args[0].replace(b'/', b'\\').lower()
        # Some Wine versions expose an empty argv[0] for the installed app.
        # Only recover its identity when both installer flags are present and
        # its process maps the exact installed executable in this Wine prefix.
        if not exe and b'--installmode' in args and b'--runapp' in args:
            try:
                lines = (proc / 'maps').read_bytes().splitlines()
                matches = [windows_path for path, windows_path in mapped_apps
                           if any(line.endswith(b' ' + path) for line in lines)]
                if len(matches) == 1:
                    exe = matches[0]
            except (OSError, PermissionError):
                pass
        name = exe.rsplit(b'\\', 1)[-1]
        if name in (b'streamupdate.exe', b'copy.exe') or (
                exe.startswith(roots) and name in (b'streamfab64.exe', b'qcef.exe')):
            found.append((int(proc.name), exe, args))
    return found


def installed_app_running(proc_root=Path('/proc')):
    # The vendor currently launches the completed application with these
    # installation-only flags. Unknown future handoffs must not trigger a stop.
    for _, exe, args in streamfab_processes(proc_root):
        if (exe.endswith(b'\\streamfab64.exe')
                and b'--installmode' in args and b'--runapp' in args):
            return True
    return False


def request_restart(marker, parent):
    marker.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(marker, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    with os.fdopen(fd, 'w') as f:
        f.write('One post-install restart requested.\n')
    os.kill(parent, signal.SIGUSR1)


def stop_streamfab(timeout=20):
    """After the user's warning, terminate only recognized installed processes."""
    if not hasattr(os, 'pidfd_open') or not hasattr(signal, 'pidfd_send_signal'):
        print('Cannot safely identify processes for post-install restart.', file=sys.stderr)
        return False
    deadline = time.monotonic() + timeout
    signaled = set()
    while time.monotonic() < deadline:
        processes = streamfab_processes()
        if any(exe.endswith((b'\\streamupdate.exe', b'\\copy.exe')) for _, exe, _ in processes):
            print('Update activity detected after Wine session exit was requested; post-install restart canceled.', file=sys.stderr)
            return False
        if not processes:
            time.sleep(2)
            return not streamfab_processes()
        for pid, exe, _ in processes:
            if pid in signaled:
                continue
            try:
                fd = os.pidfd_open(pid)
            except ProcessLookupError:
                continue
            try:
                # Hold a pidfd across revalidation, preventing PID reuse from
                # directing the signal to an unrelated process.
                current = next((p for p in streamfab_processes() if p[0] == pid), None)
                if current is None or current[1] != exe:
                    continue
                print(f'Terminating post-install StreamFab process {pid}.', flush=True)
                signal.pidfd_send_signal(fd, signal.SIGTERM)
                signaled.add(pid)
            except ProcessLookupError:
                pass
            finally:
                os.close(fd)
        time.sleep(1)
    print('StreamFab processes did not exit; post-install restart canceled.', file=sys.stderr)
    return False


def prepare_restart():
    session = os.environ.get('STREAMFAB_SETUP_SESSION')
    version6 = bool(session and (Path(session) / 'v6-verified').exists())
    if version6 and not v6_no_updater():
        print('Version 6 updater state unavailable or updater active; restart canceled.', file=sys.stderr)
        return False
    processes = streamfab_processes()
    if any(exe.endswith((b'\\streamupdate.exe', b'\\copy.exe')) for _, exe, _ in processes):
        print('Update activity detected before Wine session exit; post-install restart canceled.', file=sys.stderr)
        return False
    try:
        # Wine's -e alone continues into startup and executes Run keys. During
        # version 6 setup that can launch the updater we just dismissed. -s
        # requests shutdown only; Docker supplies the subsequent startup.
        command = ['wineboot', '-e', '-s'] if version6 else ['wineboot', '-e']
        print('Post-install cleanup: requesting Wine session exit.', flush=True)
        result = subprocess.run(command, timeout=10, check=False)
    except (OSError, subprocess.TimeoutExpired) as exc:
        print(f'Wine session shutdown failed; restart canceled: {exc}', file=sys.stderr)
        return False
    return result.returncode == 0 and stop_streamfab()


def v6_no_updater():
    """Check Wine's process snapshot before the version 6 restart handoff."""
    import tempfile
    report = Path(tempfile.mkdtemp(prefix='streamfab-v6-restart-', dir='/tmp')) / 'windows.txt'
    try:
        subprocess.Popen(['/usr/local/bin/streamfab-control', 'inspect', str(report)],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            try:
                text = report.read_text(encoding='utf-8')
            except (OSError, UnicodeError):
                time.sleep(.1)
                continue
            import re
            matches = re.findall(r'^app=([01]) companions=[01] updater=([01]) windows=\d+$', text, re.M)
            if len(matches) == 1:
                return matches[0] == ('1', '0')
            time.sleep(.1)
    except OSError:
        pass
    finally:
        try:
            report.unlink(missing_ok=True)
            report.parent.rmdir()
        except OSError:
            pass
    return False


def wait_for_pending_deadline(parent, delay=600):
    deadline = time.monotonic() + delay
    while time.monotonic() < deadline:
        if os.getppid() != parent:
            return False
        time.sleep(min(5, max(0, deadline - time.monotonic())))
    return os.getppid() == parent


def pending_notice_superseded(session, folder_failure):
    return not folder_failure and bool(session) and (Path(session) / 'warning').exists()


def storage_setup_active(session):
    if not session:
        return False
    try:
        pid = int((Path(session) / 'storage-worker').read_text(encoding='ascii'))
        if pid <= 0:
            return False
        args = (Path('/proc') / str(pid) / 'cmdline').read_bytes().split(b'\0')
        return any(Path(os.fsdecode(arg)).name == 'storage-setup-firstboot.py' for arg in args if arg)
    except (OSError, ValueError, UnicodeError):
        return False


def unsupported_setup_major(major):
    return major is not None and major not in (6, 7)


def pending_notice(parent, delay=600, folder_failure=False, installed_major=None):
    if not wait_for_pending_deadline(parent, delay):
        return
    session = os.environ.get('STREAMFAB_SETUP_SESSION')
    while not folder_failure and storage_setup_active(session):
        if os.getppid() != parent or pending_notice_superseded(session, folder_failure):
            return
        time.sleep(1)
    if pending_notice_superseded(session, folder_failure):
        return
    import tkinter as tk
    from Xlib import X, display
    placement_spec = importlib.util.spec_from_file_location('notice_placement', Path(__file__).with_name('notice-placement.py'))
    placement = importlib.util.module_from_spec(placement_spec)
    placement_spec.loader.exec_module(placement)
    root = tk.Tk()
    root.title('StreamFab setup still pending')
    # Openbox may maximize ordinary app windows. This is an always-on-top
    # notification, not an application window managed by Openbox.
    root.overrideredirect(True)
    root.resizable(False, False)
    root.attributes('-topmost', True)
    frame = tk.Frame(root, padx=16, pady=12, bg='#fff7df')
    frame.pack(fill='both', expand=True)
    message = ('Automatic folder setup could not be verified.\n'
               'After installation, in StreamFab settings select a download folder inside D:\\ and\n'
               'a temporary folder inside E:\\, save the changes, and restart the container.'
               if folder_failure else
               'StreamFab setup has not completed its automatic restart after 10 minutes.\n'
               'If installation or automatic setup is still running, let it finish. Otherwise,\n'
               'check setup logs and restart the container to finish applying fixes.')
    if folder_failure and unsupported_setup_major(installed_major):
        message += f'\nInstalled StreamFab major version {installed_major} has not been tested for automatic setup.'
    tk.Label(frame, bg='#fff7df', justify='left', text=message).pack()
    if folder_failure:
        tk.Button(frame, text='Dismiss', command=root.destroy).pack(anchor='e', pady=(8, 0))
    root.update_idletasks()
    root.geometry(f'+{max(0, root.winfo_screenwidth() - root.winfo_reqwidth() - 24)}+36')
    xdisplay = display.Display()
    def raise_notice():
        if os.getppid() != parent or pending_notice_superseded(session, folder_failure):
            root.destroy()
            return
        window = xdisplay.create_resource_object('window', root.winfo_id())
        for _ in range(8):
            ancestor = window.query_tree().parent
            if ancestor.id == xdisplay.screen().root.id:
                break
            window = ancestor
        # The X desktop can be resized after Tk calculates its geometry, or
        # the initial Tk move can be lost during Wine desktop startup. Anchor
        # the actual top-level to the current screen on each raise.
        screen = xdisplay.screen().root.get_geometry()
        geometry = window.get_geometry()
        avoid = placement.read_avoid()
        x, y = placement.position(screen.width, screen.height, geometry.width, geometry.height, avoid)
        window.configure(x=x, y=y,
                         stack_mode=X.Above)
        xdisplay.flush()
        root.after(200 if avoid else 1000, raise_notice)
    if folder_failure:
        print('Automatic folder setup could not be verified; manual folder setup is required.', flush=True)
    else:
        print('Post-install automatic restart is still pending after 10 minutes.', flush=True)
    raise_notice()
    root.mainloop()
    xdisplay.close()


def read_installed_major(prefix, parent, delay=45):
    """Read version metadata from the uniquely located installed executable."""
    deadline = time.monotonic() + delay
    while os.getppid() == parent and time.monotonic() < deadline:
        paths = [prefix / 'drive_c/Program Files/DVDFab/StreamFab/StreamFab64.exe',
                 prefix / 'drive_c/Program Files/StreamFab/StreamFab64.exe']
        found = [path for path in paths if path.is_file()]
        if len(found) > 1:
            return None
        if len(found) == 1:
            ui = None
            try:
                spec = importlib.util.spec_from_file_location('storage_adapter', '/opt/streamfab/storage-ui-adapter.py')
                if spec is None or spec.loader is None:
                    return None
                adapter = importlib.util.module_from_spec(spec)
                spec.loader.exec_module(adapter)
                ui = adapter.WineUI(prefix, lambda: os.getppid() != parent)
                wine_path = 'Z:' + str(found[0]).replace('/', '\\')
                result, _, _, major, _ = ui.invoke('file-version', wine_path)
                return major if result == 0 and major else None
            except Exception:
                # Version is optional for the warning; never suppress the
                # folder warning just because this best-effort query failed.
                return None
            finally:
                if ui is not None:
                    ui.close()
        time.sleep(2)
    return None


def restart_ready(prefix):
    return installed_app_running() and storage_setup_completed(prefix)


def main():
    parent = int(sys.argv[1])
    prefix = Path(os.environ['WINEPREFIX'])
    marker = prefix / '.streamfab-compat' / 'postinstall-restart-requested'
    if marker.exists():
        return
    while os.getppid() == parent:
        if restart_ready(prefix):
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
    def cancel_restart():
        print('Post-install restart canceled from the notification.', flush=True)
        root.destroy()
    tk.Button(frame, text='Cancel restart', command=cancel_restart).pack(pady=(10, 0))
    root.protocol('WM_DELETE_WINDOW', cancel_restart)
    root.update_idletasks()
    root.geometry(f'+{max(0, root.winfo_screenwidth() - root.winfo_reqwidth() - 24)}+36')
    xdisplay = display.Display()
    remaining = 30

    def tick():
        nonlocal remaining
        if os.getppid() != parent:
            print('Post-install restart canceled: startup process exited.', flush=True)
            root.destroy()
            return
        if not installed_app_running():
            print('Post-install restart canceled: installed application no longer detected.', flush=True)
            root.destroy()
            return
        if not storage_setup_completed(prefix):
            print('Post-install restart canceled: setup verification no longer valid.', flush=True)
            root.destroy()
            return
        if remaining == 0:
            try:
                request_restart(marker, parent)
            except (OSError, ProcessLookupError) as exc:
                print(f'Post-install restart was not requested: {exc}', file=sys.stderr)
            root.destroy()
            return
        text.set('StreamFab installation finished. The container will close\n'
                 f'StreamFab and restart in {remaining} seconds to finish setup.\n'
                 'Unsaved work may be lost. Save work or cancel.')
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
    if len(sys.argv) == 2 and sys.argv[1] == '--cleanup':
        sys.exit(0 if prepare_restart() else 1)
    elif len(sys.argv) == 3 and sys.argv[1] == '--pending':
        pending_notice(int(sys.argv[2]))
    elif len(sys.argv) == 3 and sys.argv[1] == '--storage-warning':
        prefix = Path(os.environ['WINEPREFIX'])
        if not storage_setup_verified(prefix, require_option=False, allow_other_folders=True):
            parent = int(sys.argv[2])
            major = read_installed_major(prefix, parent)
            pending_notice(parent, delay=0, folder_failure=True, installed_major=major)
    else:
        main()

#!/usr/bin/env python3
"""Run first-install storage setup and record success for the restart gate."""
import importlib.util
import os
import subprocess
import sys
import threading
import time
from pathlib import Path


def load(name, filename):
    spec = importlib.util.spec_from_file_location(name, Path('/opt/streamfab') / filename)
    if spec is None or spec.loader is None:
        raise RuntimeError('setup component unavailable')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def main():
    parent = int(sys.argv[1])
    session = Path(os.environ['STREAMFAB_SETUP_SESSION'])
    prefix = Path(os.environ['WINEPREFIX'])
    postinstall = load('postinstall', 'postinstall-restart.py')
    deadline = time.monotonic() + 600
    while os.getppid() == parent and time.monotonic() < deadline:
        if postinstall.installed_app_running():
            break
        time.sleep(2)
    else:
        print('Storage setup did not detect the installed application.', flush=True)
        if (os.getppid() == parent and
            not postinstall.storage_setup_verified(prefix, require_option=False, allow_other_folders=True)):
            (session / 'warning').touch(mode=0o600, exist_ok=True)
            major = postinstall.read_installed_major(prefix, parent, delay=4)
            postinstall.pending_notice(parent, delay=0, folder_failure=True, installed_major=major)
        return 1

    canceled = threading.Event()
    stopping_notice = threading.Event()
    os.environ['STREAMFAB_SETUP_CANCEL'] = 'Z:' + str(session / 'cancel').replace('/', '\\')
    notice = None
    ui = None
    gate = None
    try:
        progress_path = session / 'progress'
        def progress(step):
            temporary_progress = session / 'progress.tmp'
            temporary_progress.write_text(str(step), encoding='ascii')
            os.replace(temporary_progress, progress_path)

        progress(1)
        notice = subprocess.Popen([sys.executable, '/opt/streamfab/storage-setup-notice.py', str(progress_path)],
                                  stdout=subprocess.PIPE, text=True, bufsize=1)

        def watch_notice():
            for line in notice.stdout:
                if line.strip() == 'CANCEL':
                    canceled.set()
                    (session / 'cancel').touch(mode=0o600, exist_ok=True)
            # Failure or unexpected closure must never leave automation running.
            if not stopping_notice.is_set():
                canceled.set()
                (session / 'cancel').touch(mode=0o600, exist_ok=True)

        threading.Thread(target=watch_notice, daemon=True).start()
        gate_module = load('storage_input_gate', 'vnc-input-gate.py')
        gate = gate_module.InputGate(session)
        gate.acquire()
        print('VNC viewer input blocked for automatic setup.', flush=True)
        adapter = load('storage_adapter', 'storage-ui-adapter.py')
        flow = load('storage_flow', 'storage-setup-flow.py')
        ui = adapter.WineUI(prefix, lambda: canceled.is_set() or os.getppid() != parent or not gate.healthy(),
                            progress=progress, input_locked=gate.healthy)
        settings = adapter.SavedSettings(prefix)
        flow.run(ui, settings, first_install=True,
                 cancelled=lambda: canceled.is_set() or os.getppid() != parent or not gate.healthy(),
                 progress=progress)
        if canceled.is_set() or os.getppid() != parent or not gate.healthy():
            raise RuntimeError('setup canceled')
        gate.release()
        print('VNC viewer input restored after automatic setup.', flush=True)
        gate = None
        progress(13)
        temporary = session / 'complete.tmp'
        temporary.write_text('verified\n', encoding='ascii')
        (prefix / '.streamfab-compat/storage-setup-pending').unlink(missing_ok=True)
        os.replace(temporary, session / 'complete')
        print('First-install storage settings verified.', flush=True)
        return 0
    except Exception as exc:
        # A timed-out Wine launcher may still have a worker in flight. Signal
        # cancellation before showing any warning so it cannot send late input.
        canceled.set()
        try:
            (session / 'cancel').touch(mode=0o600, exist_ok=True)
        except OSError:
            print('Could not record setup cancellation.', file=sys.stderr, flush=True)
        print('First-install storage setup did not complete: ' + str(exc), file=sys.stderr, flush=True)
        if gate is not None:
            try:
                gate.release()
                if (session / 'vnc-input-restored').exists():
                    print('VNC viewer input restored after setup failure.', flush=True)
            except Exception as release_error:
                print('Could not restore VNC input: ' + str(release_error), file=sys.stderr, flush=True)
            gate = None
        if not postinstall.storage_setup_verified(prefix, require_option=False, allow_other_folders=True) and os.getppid() == parent:
            # Keep the notice process parented to this worker; it exits when the
            # container restarts. No keyboard or mouse grab is used.
            if notice is not None and notice.poll() is None:
                stopping_notice.set()
                notice.terminate()
                try:
                    notice.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    notice.kill()
                    notice.wait()
                notice = None
            (session / 'warning').touch(mode=0o600, exist_ok=True)
            postinstall.pending_notice(parent, delay=0, folder_failure=True,
                                       installed_major=getattr(ui, 'installed_major', None))
        return 1
    finally:
        if gate is not None:
            try:
                gate.release()
                if (session / 'vnc-input-restored').exists():
                    print('VNC viewer input restored during setup cleanup.', flush=True)
            except Exception as release_error:
                print('Could not restore VNC input: ' + str(release_error), file=sys.stderr, flush=True)
        if ui is not None:
            try:
                ui.close()
            except OSError:
                print('Could not stop cached UI session.', file=sys.stderr, flush=True)
        if notice is not None and notice.poll() is None:
            stopping_notice.set()
            notice.terminate()
            try:
                notice.wait(timeout=5)
            except subprocess.TimeoutExpired:
                notice.kill()
                notice.wait()


if __name__ == '__main__':
    sys.exit(main())

"""Run inside a disposable exact-base Xvnc fixture, never a user desktop."""
import importlib.util
import os
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


gate = load('gate', '/work/vnc-input-gate.py')


def values():
    v = gate.VncSettings()
    try:
        return tuple(v.get(name).lower() for name in gate.PARAMS)
    finally:
        v.close()


def wait_for(predicate, description):
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if predicate():
            return
        time.sleep(.1)
    raise AssertionError('timed out: ' + description)


original = values()
assert all(v in ('on', '1', 'true') for v in original), original
with tempfile.TemporaryDirectory() as d:
    g = gate.InputGate(d)
    g.acquire()
    assert g.healthy()
    assert all(v in ('off', '0', 'false') for v in values()), values()
    g.release()
    assert values() == original
    print('normal release restored input', flush=True)

with tempfile.TemporaryDirectory() as d:
    g = gate.InputGate(d)
    g.acquire()
    os.kill(g.process.pid, signal.SIGKILL)
    g.process.wait(timeout=5)
    assert not g.healthy()
    g.release()
    assert values() == original
    print('killed guard recovered by parent', flush=True)

with tempfile.TemporaryDirectory() as d:
    code = (
        "import importlib.util,os; "
        "s=importlib.util.spec_from_file_location('g','/work/vnc-input-gate.py'); "
        "m=importlib.util.module_from_spec(s); s.loader.exec_module(m); "
        "g=m.InputGate(os.environ['GATE_TEST_DIR']); g.acquire(); "
        "print('locked',flush=True); os._exit(0)"
    )
    env = dict(os.environ, GATE_TEST_DIR=d)
    proc = subprocess.run([sys.executable, '-c', code], env=env, capture_output=True, text=True, timeout=20)
    assert proc.returncode == 0 and 'locked' in proc.stdout, (proc.returncode, proc.stdout, proc.stderr)
    wait_for(lambda: (Path(d) / 'vnc-input-restored').exists(), 'parent-death restoration')
    assert values() == original
    print('worker death recovered by guard', flush=True)

#!/usr/bin/env python3
"""Temporarily disable viewer input; restore it if the setup worker exits."""
import json
import os
import signal
import subprocess
import sys
import time
from pathlib import Path

from Xlib import display
from Xlib.protocol import rq


class GetParam(rq.ReplyRequest):
    _request = rq.Struct(rq.Card8('opcode'), rq.Opcode(1), rq.RequestLength(),
                         rq.LengthOf('parameter', 1), rq.Pad(3), rq.String8('parameter'))
    _reply = rq.Struct(rq.ReplyCode(), rq.Card8('success'), rq.Card16('sequence_number'),
                       rq.ReplyLength(), rq.LengthOf('value', 2), rq.Pad(22), rq.String8('value'))


class SetParam(rq.ReplyRequest):
    _request = rq.Struct(rq.Card8('opcode'), rq.Opcode(0), rq.RequestLength(),
                         rq.LengthOf('parameter', 2), rq.LengthOf('value', 2),
                         rq.String8('parameter'), rq.String8('value'))
    _reply = rq.Struct(rq.ReplyCode(), rq.Card8('success'), rq.Card16('sequence_number'),
                       rq.ReplyLength(), rq.Pad(24))


PARAMS = ('AcceptKeyEvents', 'AcceptPointerEvents')


class VncSettings:
    def __init__(self):
        self.d = display.Display()
        ext = self.d.query_extension('TIGERVNC')
        if not ext or not ext.present:
            self.d.close()
            raise RuntimeError('TigerVNC extension unavailable')
        self.opcode = ext.major_opcode

    def get(self, name):
        result = GetParam(display=self.d.display, opcode=self.opcode, parameter=name)
        if not result.success:
            raise RuntimeError('VNC parameter unavailable: ' + name)
        return result.value

    def set(self, name, value):
        result = SetParam(display=self.d.display, opcode=self.opcode, parameter=name, value=value)
        if not result.success:
            raise RuntimeError('VNC parameter change rejected: ' + name)
        actual = self.get(name).casefold()
        wanted = value.casefold()
        truth = {'on', '1', 'true'}
        false = {'off', '0', 'false'}
        if not ((actual in truth and wanted in truth) or (actual in false and wanted in false)):
            raise RuntimeError('VNC parameter verification failed: ' + name)

    def close(self):
        self.d.close()


def restore(session):
    values = json.loads((session / 'vnc-input-original.json').read_text(encoding='ascii'))
    if set(values) != set(PARAMS) or any(str(v).casefold() not in ('on', 'off', '1', '0', 'true', 'false') for v in values.values()):
        raise RuntimeError('invalid VNC input snapshot')
    vnc = VncSettings()
    try:
        for name in PARAMS:
            vnc.set(name, str(values[name]))
    finally:
        vnc.close()


def guard(parent, session):
    session = Path(session)
    vnc = None
    saved = False
    def stop(_signum, _frame):
        raise SystemExit(1)
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    try:
        vnc = VncSettings()
        values = {name: vnc.get(name) for name in PARAMS}
        overrides = {x.strip().casefold() for x in vnc.get('AllowOverride').split(',')}
        if not {x.casefold() for x in PARAMS}.issubset(overrides):
            raise RuntimeError('VNC input parameters are not overridable')
        tmp = session / 'vnc-input-original.tmp'
        tmp.write_text(json.dumps(values), encoding='ascii')
        os.replace(tmp, session / 'vnc-input-original.json')
        saved = True
        for name in PARAMS:
            vnc.set(name, 'off')
        (session / 'vnc-input-locked').touch(mode=0o600)
        deadline = time.monotonic() + 900
        while os.getppid() == parent and time.monotonic() < deadline and not (session / 'vnc-input-release').exists():
            if any(vnc.get(name).casefold() not in ('off', '0', 'false') for name in PARAMS):
                raise RuntimeError('VNC input lock changed unexpectedly')
            time.sleep(.5)
    except Exception as exc:
        print('VNC input gate failed: ' + str(exc), file=sys.stderr, flush=True)
        (session / 'vnc-input-error').touch(mode=0o600, exist_ok=True)
    finally:
        if vnc is not None:
            vnc.close()
        if saved:
            try:
                restore(session)
                (session / 'vnc-input-restored').touch(mode=0o600, exist_ok=True)
            except Exception as exc:
                print('VNC input restoration failed: ' + str(exc), file=sys.stderr, flush=True)
                (session / 'vnc-input-error').touch(mode=0o600, exist_ok=True)


class InputGate:
    def __init__(self, session):
        self.session = Path(session)
        self.process = None

    def acquire(self):
        self.process = subprocess.Popen([sys.executable, __file__, 'guard', str(os.getpid()), str(self.session)])
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            if (self.session / 'vnc-input-error').exists() or self.process.poll() is not None:
                raise RuntimeError('VNC input gate could not start')
            if (self.session / 'vnc-input-locked').exists():
                return
            time.sleep(.1)
        raise RuntimeError('VNC input gate timed out')

    def healthy(self):
        return bool(self.process and self.process.poll() is None and
                    (self.session / 'vnc-input-locked').exists() and
                    not (self.session / 'vnc-input-error').exists())

    def release(self):
        if not self.process:
            return
        (self.session / 'vnc-input-release').touch(mode=0o600, exist_ok=True)
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.terminate()
            try:
                self.process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
        if (self.session / 'vnc-input-original.json').exists() and not (self.session / 'vnc-input-restored').exists():
            restore(self.session)
            (self.session / 'vnc-input-restored').touch(mode=0o600, exist_ok=True)


if __name__ == '__main__':
    if len(sys.argv) != 4 or sys.argv[1] != 'guard':
        sys.exit(2)
    guard(int(sys.argv[2]), sys.argv[3])

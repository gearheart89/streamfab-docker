#!/usr/bin/env python3
"""Exercise remote and local X input against a disposable Xvnc fixture."""
import socket
import struct
import time
import importlib.util
import tempfile

from Xlib import X, XK, display
from Xlib.ext import xtest


def receive(sock, count):
    data = b''
    while len(data) < count:
        part = sock.recv(count - len(data))
        if not part:
            raise RuntimeError('VNC disconnected')
        data += part
    return data


def connect():
    sock = socket.create_connection(('127.0.0.1', 5994), timeout=5)
    sock.settimeout(5)
    if not receive(sock, 12).startswith(b'RFB 003.'):
        raise RuntimeError('Unexpected VNC version')
    sock.sendall(b'RFB 003.008\n')
    count = receive(sock, 1)[0]
    if 1 not in receive(sock, count):
        raise RuntimeError('Fixture does not offer no-auth security')
    sock.sendall(b'\x01')
    if struct.unpack('>I', receive(sock, 4))[0] != 0:
        raise RuntimeError('VNC security failed')
    sock.sendall(b'\x01')
    init = receive(sock, 24)
    receive(sock, struct.unpack('>I', init[20:24])[0])
    return sock


def main():
    d = display.Display()
    root = d.screen().root
    window = root.create_window(30, 30, 200, 150, 0, d.screen().root_depth,
                                X.InputOutput, X.CopyFromParent,
                                event_mask=X.KeyPressMask | X.ButtonPressMask)
    window.map()
    window.set_input_focus(X.RevertToParent, X.CurrentTime)
    d.sync()
    sock = connect()
    def events():
        time.sleep(.3)
        d.sync()
        found = []
        while d.pending_events():
            ev = d.next_event()
            if ev.type in (X.KeyPress, X.ButtonPress):
                found.append(ev.type)
        return found
    def remote():
        sock.sendall(struct.pack('>BBHH', 5, 0, 70, 70))
        sock.sendall(struct.pack('>BBHH', 5, 1, 70, 70))
        sock.sendall(struct.pack('>BBHH', 5, 0, 70, 70))
        sock.sendall(struct.pack('>BBHI', 4, 1, 0, XK.string_to_keysym('a')))
        sock.sendall(struct.pack('>BBHI', 4, 0, 0, XK.string_to_keysym('a')))
        return events()
    directory = tempfile.TemporaryDirectory()
    spec = importlib.util.spec_from_file_location('gate', '/work/vnc-input-gate.py')
    gate_module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(gate_module)
    guard = gate_module.InputGate(directory.name)
    try:
        events()
        before = remote()
        print('remote before:', before, flush=True)
        assert X.KeyPress in before and X.ButtonPress in before
        guard.acquire()
        blocked = remote()
        print('remote disabled:', blocked, flush=True)
        assert not blocked
        keycode = d.keysym_to_keycode(XK.string_to_keysym('a'))
        xtest.fake_input(d, X.KeyPress, keycode)
        xtest.fake_input(d, X.KeyRelease, keycode)
        d.sync()
        local = events()
        print('local XTEST disabled:', local, flush=True)
        assert X.KeyPress in local
    finally:
        guard.release()
        restored = remote()
        print('remote restored:', restored, flush=True)
        assert X.KeyPress in restored and X.ButtonPress in restored
        sock.close()
        window.destroy()
        d.close()
        directory.cleanup()


if __name__ == '__main__':
    main()

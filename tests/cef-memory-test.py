#!/usr/bin/env python3
"""Exercise dynamic section validation and cache refresh with synthetic PE files."""
import importlib.util
from pathlib import Path
import struct
import tempfile

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('cef_prepare', root / 'rootfs/cef-memory/prepare.py')
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

def make_pe(path, *, raw_size=1024, virtual_size=900, flags=0x60000020, offset=1536):
    data = bytearray(offset + raw_size + 512)
    data[:2] = b'MZ'
    struct.pack_into('<I', data, 60, 128)
    data[128:132] = b'PE\0\0'
    struct.pack_into('<HHIIIHH', data, 132, 0x8664, 1, 0, 0, 0, 240, 0x2022)
    struct.pack_into('<H', data, 152, 0x20b)
    struct.pack_into('<I', data, 184, 4096)
    section = 152 + 240
    data[section:section + 8] = b'.text\0\0\0'
    struct.pack_into('<IIII', data, section + 8, virtual_size, 4096, raw_size, offset)
    struct.pack_into('<I', data, section + 36, flags)
    data[offset:offset + raw_size] = bytes([0x42]) * raw_size
    path.write_bytes(data)

with tempfile.TemporaryDirectory() as work:
    work = Path(work)
    source, cache = work / 'libcef.dll', work / 'cache'
    make_pe(source)
    first = mod.prepare(source, cache).split(':')
    assert first[-2:] == ['1536', '4096']
    assert (cache / 'cef-text').read_bytes() == b'B' * 1024 + bytes(3072)
    # Metadata-only changes must not invalidate a compatible code cache.
    with source.open('r+b') as f:
        f.seek(-1, 2); f.write(b'X')
    mod.prepare(source, cache)
    assert (cache / 'cef-text').stat().st_ino == int(first[6])
    # Updated executable bytes must rebuild the cache without an allowlist.
    with source.open('r+b') as f:
        f.seek(1536); f.write(b'C')
    mod.prepare(source, cache)
    assert (cache / 'cef-text').read_bytes().startswith(b'C' + b'B' * 1023)
    # A corrupted cache is rebuilt.
    with (cache / 'cef-text').open('r+b') as f:
        f.seek(-1, 2); f.write(b'X')
    mod.prepare(source, cache)
    assert (cache / 'cef-text').read_bytes().endswith(bytes(3072))
    for params in ({'flags': 0xe0000020}, {'offset': 4096}, {'virtual_size': 10000}):
        make_pe(source, **params)
        try:
            mod.prepare(source, cache)
        except ValueError:
            pass
        else:
            raise AssertionError('unsupported layout accepted: ' + repr(params))
print('CEF layout and cache tests passed')

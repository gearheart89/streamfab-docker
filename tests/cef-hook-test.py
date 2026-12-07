#!/usr/bin/env python3
"""Check the native hook maps the prepared file and rejects changed identities."""
import ctypes
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('cef_prepare', root / 'rootfs/cef-memory/prepare.py')
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)

if len(sys.argv) > 1 and sys.argv[1] == 'child':
    libc = ctypes.CDLL(None, use_errno=True)
    libc.mmap.restype = ctypes.c_void_p
    libc.mmap.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_long]
    addr = libc.mmap(None, 4096, 3, 0x22, -1, 0)
    assert addr != ctypes.c_void_p(-1).value
    fd = os.open(os.environ['STREAMFAB_CEF_SOURCE'], os.O_RDONLY)
    result = libc.mmap(addr, 4096, 3, 0x12, fd, 1536)
    if sys.argv[2] == 'enabled':
        assert result == addr and ctypes.string_at(result, 4) == b'TEST'
        assert os.environ['STREAMFAB_CEF_CACHE'] in Path('/proc/self/maps').read_text()
    else:
        assert result == ctypes.c_void_p(-1).value
    os.close(fd)
    sys.exit(0)

with tempfile.TemporaryDirectory() as d:
    d = Path(d)
    source, cache = d / 'libcef.dll', d / 'cache'
    source.write_bytes(bytes(1536) + b'TEST' + bytes(508))
    cache.mkdir(mode=0o700)
    target = cache / 'cef-text'
    target.write_bytes(b'TEST' + bytes(4092))
    target.chmod(0o600)
    identity = mod.identity(source.stat()) + mod.identity(target.stat()) + (1536, 4096)
    env = dict(os.environ, LD_PRELOAD=sys.argv[1], STREAMFAB_CEF_SOURCE=str(source),
               STREAMFAB_CEF_CACHE=str(target), STREAMFAB_CEF_IDENTITY=':'.join(map(str, identity)))
    subprocess.run([sys.executable, __file__, 'child', 'enabled'], env=env, check=True)
    target.touch()
    subprocess.run([sys.executable, __file__, 'child', 'disabled'], env=env, check=True)
print('CEF hook mapping and stale-cache fallback passed')

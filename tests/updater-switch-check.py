import hashlib, importlib.util, os, sys, tempfile
from pathlib import Path
spec = importlib.util.spec_from_file_location('compat', '/opt/compat.py')
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
with tempfile.TemporaryDirectory() as td:
    root = Path(td); app = root / 'app'; app.mkdir(); prefix = root / 'prefix'
    target = app / 'StreamUpdate.exe'; original = b'original'; patched = b'patched'
    m.ORIGINAL = hashlib.sha256(original).hexdigest()
    m.PATCHED = hashlib.sha256(patched).hexdigest()
    m.patch_bytes = lambda _: patched
    m.updater_running = lambda: False
    os.environ['WINEPREFIX'] = str(prefix); sys.argv = ['compat', str(app)]
    target.write_bytes(original)
    for value in ('false', '1', '', None):
        if value is None: os.environ.pop('STREAMFAB_UPDATER_MAP_FIX', None)
        else: os.environ['STREAMFAB_UPDATER_MAP_FIX'] = value
        assert m.main() == 0 and target.read_bytes() == original
    os.environ['STREAMFAB_UPDATER_MAP_FIX'] = 'true'
    assert m.main() == 0 and target.read_bytes() == patched
    os.environ.pop('STREAMFAB_UPDATER_MAP_FIX')
    assert m.main() == 0 and target.read_bytes() == original
    sys.argv = ['compat', str(app), '--restore']
    assert m.main() == 0
    sys.argv = ['compat', str(app)]
    os.environ['STREAMFAB_UPDATER_MAP_FIX'] = 'true'
    assert m.main() == 0 and target.read_bytes() == patched
    print('updater selection and fallback passed')

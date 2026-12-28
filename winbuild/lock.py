"""Optional maintenance: regenerate package lock from an independently trusted MSYS2 ucrt64.db."""
from pathlib import Path
import sys, tarfile
names = 'gcc binutils crt gmp headers isl libgcc libstdc++ mpc mpfr windows-default-manifest winpthreads zlib zstd libwinpthread gettext-runtime libiconv fftw hackrf libusb libgomp libquadmath'.split()
d = {}
with tarfile.open(sys.argv[1]) as db:
    for m in db:
        if not m.isfile(): continue
        stream = db.extractfile(m)
        assert stream is not None
        p = dict(x.split('\n',1) for x in stream.read().decode().strip().split('\n\n') if '\n' in x)
        n = p['%NAME%'].removeprefix('mingw-w64-ucrt-x86_64-')
        if n in names: d[n] = p['%SHA256SUM%']+'  '+p['%FILENAME%']
Path(__file__).with_name('packages.sha256').write_text(''.join(d[n]+'\n' for n in names))

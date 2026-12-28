"""Build receiver, package dependencies and run offline tests. Never opens a radio."""
import os, re, shutil, subprocess, sys
from pathlib import Path

here = Path(__file__).resolve().parent
root = here.parent
obj = here/'obj'
bin_dir = root/'bin'
tools = Path(os.environ.get('BICH_TOOLS','E:/BichTools'))/'ucrt64/bin'
os.environ['PATH'] = str(tools)+os.pathsep+os.environ['PATH']
obj.mkdir(exist_ok=True)
bin_dir.mkdir(exist_ok=True)
os.chdir(root/'native')
cc = [tools/'gcc.exe','-O3','-std=gnu11','-Wall','-Wextra','-DHAVE_SSE3','-DHAVE_SSE4_1','-msse4.1','-Ithird_party/turbofec/include']
fec = Path('third_party/turbofec/src')
objects = []
for src in [Path('dsp.c'),Path('empty.c'),fec/'turbo_dec.c',fec/'turbo_enc.c',fec/'turbo_rate_match.c']:
    dest = obj/(src.stem+'.o')
    extra = ['-Wno-unused-parameter'] if src.parent == fec else []
    subprocess.run([*cc,*extra,'-c',src,'-o',dest],check=True)
    objects.append(dest)
for name in ['main','test_rx','test_dsp','test_empty']:
    dest = bin_dir/'droneid_rx.exe' if name=='main' else obj/(name+'.exe')
    subprocess.run([*cc,name+'.c',*objects,'-lhackrf','-lfftw3f','-lm','-pthread','-Wl,--stack,8388608','-s','-o',dest],check=True)

pending = [bin_dir/'droneid_rx.exe']
for exe in ['hackrf_info.exe','hackrf_transfer.exe']:
    shutil.copy2(tools/exe,bin_dir)
    pending.append(bin_dir/exe)
seen = set()
while pending:
    pe = pending.pop()
    headers = subprocess.check_output([tools/'objdump.exe','-p',pe],text=True)
    assert 'pei-x86-64' in headers
    for dll in re.findall(r'DLL Name: (\S+)',headers):
        if dll.lower() in seen: continue
        seen.add(dll.lower())
        if (tools/dll).is_file():
            shutil.copy2(tools/dll,bin_dir)
            pending.append(bin_dir/dll)
            print('Bundled',dll,flush=True)
        elif not dll.lower().startswith('api-ms-win-') and not (Path(os.environ['SystemRoot'])/'System32'/dll).exists():
            raise RuntimeError(f'{pe}: missing {dll}')
subprocess.run([sys.executable,here/'test_package.py'],check=True)
subprocess.run([obj/'test_rx.exe'],check=True)
for sample in ['mini2_sm','mavic_air_2']:
    print('test_dsp:',sample,flush=True)
    subprocess.run([obj/'test_dsp.exe',root/'samples'/sample,'50e6'],stdout=subprocess.DEVNULL,check=True)
if (root/'tests/1001_empty.cs8').exists():
    subprocess.run([obj/'test_empty.exe'],check=True)
else:
    print('SKIP optional tests/1001_empty.cs8 (not present)')

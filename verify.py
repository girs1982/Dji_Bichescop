from pathlib import Path
import subprocess as sp, tempfile, shutil,sys,os
root=Path(__file__).resolve().parent
with tempfile.TemporaryDirectory(dir=os.environ['TMPDIR']) as d:
 exe=Path(d)/'Bichescope.exe'
 src=root.parent/'Bichescope.exe'
 assert src.exists(),'Windows standalone EXE missing'
 shutil.copy2(src,exe)
 def run(*a): sp.run([exe,*a],cwd=d,check=True,timeout=60)
 run('--selftest')
 assert list(Path(d).iterdir())==[exe], 'Sidecars created beside EXE'
 run('--smoke')
 print((Path(d)/'smoke.log').read_text())
 for name in ['mini2_sm','mavic_air_2']:
  run('--verify',root/'samples'/name)
 print((Path(d)/'verify.log').read_text())
 print('Standalone: OK')

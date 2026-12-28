from pathlib import Path
import zipfile,shutil,subprocess,os
base=Path(__file__).resolve().parent
os.chdir(base)
for required in ['bin/droneid_rx.exe','bin/hackrf_info.exe','bin/generator.exe','bin/test_tx.exe','bin/pluto/pluto.exe','bin/pluto/libiio.dll','drivers/setup.ps1']:
 assert Path(required).is_file(), required
with zipfile.ZipFile('desktop/payload.zip','w',zipfile.ZIP_DEFLATED) as z:
 for f in Path('bin').rglob('*'):
  if f.is_file() and f.suffix.lower() in ('.exe','.dll','.txt','.md') and f.name not in ['hackrf_transfer.exe','test_pluto.exe']:z.write(f,f.relative_to('bin'))
 for f in Path('drivers').rglob('*'):
  if f.is_file() and f.suffix.lower() not in ('.log','.tmp','.py','.pyc'):z.write(f)
 for name in ['map.html','models.json']:z.write('linux_gui/'+name,name)
 z.write('LICENSE');z.write('native/third_party/turbofec/COPYING','TurboFEC.txt');z.write('E:/BichUI/ad/LICENSE','ad9361.txt')
subprocess.run(['dotnet','publish','desktop','-c','Release','-r','win-x64','--self-contained','true','-o','E:/BichUI/publish'],check=True)
shutil.copy2('E:/BichUI/publish/Bichescope.exe',os.environ.get('BICH_OUTPUT','../Bichescope.exe'))

from pathlib import Path
import hashlib,subprocess,zipfile,shutil
root=Path('E:/BichUI');root.mkdir(exist_ok=True,parents=True)
for name,url,sha in [('iio.zip','https://github.com/analogdevicesinc/libiio/releases/download/v0.26/Windows.zip','4ad4a8c6b3f7145922c122dcfc51d693f0d3f9a0054fb2228814ce58c538a6ca'),('iio.h','https://raw.githubusercontent.com/analogdevicesinc/libiio/v0.26/iio.h','7ca6fd3fcbc354b3fc7463df44d244fe2cb5bf22c68f18388d9b5f372d20e73c')]:
 path=root/name
 if not path.exists():subprocess.run(['curl','-fsSL',url,'-o',path],check=True)
 assert hashlib.sha256(path.read_bytes()).hexdigest()==sha
if not (root/'ad').exists():subprocess.run(['git','clone','--depth','1','-b','v0.3','https://github.com/analogdevicesinc/libad9361-iio',root/'ad'],check=True)
assert subprocess.check_output(['git','-C',root/'ad','rev-parse','HEAD']).strip()==b'7cc4cdbf575571d3b8581b183bea4591861e99fb'
out=Path('bin/pluto');out.mkdir(exist_ok=True,parents=True)
with zipfile.ZipFile(root/'iio.zip') as z:
 for n in z.namelist():
  if n.startswith('Windows-VS-2019-x64/') and (n.endswith('.dll') or n.endswith('iio_info.exe')) and not n.endswith('sharp.dll'):
   shutil.copy2(z.extract(n,root),out)
subprocess.run([out/'iio_info.exe','-V'],check=True)

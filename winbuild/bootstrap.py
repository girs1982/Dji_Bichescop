"""Python 3.14+, Windows curl. Extract pinned UCRT64 packages without installing MSYS2."""
from pathlib import Path
import concurrent.futures, hashlib, subprocess, tarfile, os

base = Path(os.environ.get('BICH_TOOLS','E:/BichTools'))
base.mkdir(parents=True,exist_ok=True)
mirrors = ['https://mirrors.tuna.tsinghua.edu.cn/msys2','https://mirrors.ustc.edu.cn/msys2','https://repo.msys2.org']

def fetch(line):
    sha, name = line.split()
    archive = base/name
    for mirror in mirrors:
        if archive.exists() and hashlib.file_digest(archive.open('rb'),'sha256').hexdigest() == sha:
            break
        subprocess.run(['curl','-fsSL','--connect-timeout','12','--speed-limit','4096','--speed-time','15','-o',archive,mirror+'/mingw/ucrt64/'+name])
    if not archive.exists() or hashlib.file_digest(archive.open('rb'),'sha256').hexdigest() != sha:
        raise ValueError(name)
    print('Verified', name,flush=True)
    return archive

if __name__ == '__main__':
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        jobs = [pool.submit(fetch,line) for line in Path(__file__).with_name('packages.sha256').read_text().splitlines()]
        for job in concurrent.futures.as_completed(jobs):
            with tarfile.open(job.result(),'r|zst') as t:
                for entry in t:
                    if entry.name.startswith('ucrt64/') and (entry.isfile() or entry.islnk()):
                        t.extract(entry,base,filter='data')
    print(base/'ucrt64/bin/gcc.exe')

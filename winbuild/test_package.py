"""Hardware-free portable distribution smoke test."""
import json, os, shutil, subprocess, tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    for name in ['droneid_rx.exe','hackrf_info.exe','hackrf_transfer.exe']:
        assert (root/'bin'/name).is_file(), f'Missing {name}'
        shutil.copy(root/'bin'/name, tmp)
    for dll in (root/'bin').glob('*.dll'):
        shutil.copy(dll, tmp)
    def run(*args, data=b''):
        p = subprocess.run([Path(tmp)/'droneid_rx.exe', *args], input=data, capture_output=True,
                           cwd=tmp, env=dict(os.environ, PATH=os.environ['SystemRoot']+'\\System32'), timeout=30)
        assert p.returncode == 0, (p.returncode, p.stderr)
        return p
    assert b'--input' in run('--help').stdout
    assert b'Offline samples: 2,' in run('--input','-','--format','cs8',data=b'\x1a\r\n\0').stderr
    for name in ('mini2_sm', 'mavic_air_2'):
        path = root/'samples'/name
        p = run('--input',path,'--format','cf32','--sample-rate','50e6')
        packets = [json.loads(line) for line in p.stdout.splitlines()]
        assert packets and all(x['crc_valid'] and 'serial_number' in x for x in packets)
        assert f'Offline samples: {path.stat().st_size//8},'.encode() in p.stderr
        assert f'CRC-valid packets: {len(packets)},'.encode() in p.stderr
        print(name, p.stderr.decode().strip(), [(x['device_type'], x['sequence_number']) for x in packets])

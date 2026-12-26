"""Run after make -C linux_gui test, passing the original 2444.5 MHz CS8 capture."""
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
with open(sys.argv[1], 'rb') as f:
    f.seek(2 * (8532855 - 16000))
    iq = f.read(65536)
assert len(iq) == 65536
for cmd in ([root/'native/droneid_rx', '--input', '-', '--format', 'cs8', '--sample-rate', '15360000', '--frequency', '2444500000'], [root/'linux_gui/test_pluto']):
    result = subprocess.check_output(cmd, input=iq)
    assert result, cmd
    packet = json.loads(result)
    assert packet['crc_valid'] and packet['version'] == 3 and packet['sequence_number'] == 535
    assert packet['device_type'] == 68 and len(packet['serial_number']) == 16
    assert not packet['coordinates_valid'] and 'latitude' not in packet and 'longitude' not in packet
    frame = bytes.fromhex(packet['frame_hex'])
    assert len(frame) == 176 and frame[7:23].decode() == packet['serial_number']
    assert packet['crc16'] == '529f' and packet['crc24a'] == '336f92'
    assert packet['raw_i32_23'] == 20056 and packet['raw_i32_27'] == 13952
    print(cmd[0].name, 'Mavic 3 OK')

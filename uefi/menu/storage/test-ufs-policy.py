#!/usr/bin/env python3
"""Run the C policy under sanitizers against original-instruction fixtures."""
import argparse
import json
from pathlib import Path
import subprocess

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--fixtures',type=Path,required=True)
parser.add_argument('--output-dir',type=Path,required=True)
args=parser.parse_args()
args.output_dir.mkdir(parents=True,exist_ok=False)
cases=json.loads(args.fixtures.read_text())['cases']
expected={
    'read10':1,'write10':0,'unmap':0,'sync_cache':0,'test_unit_ready':1,
    'wake_device':2,'sleep_device':0,'request_sense':1,'inquiry':1,
    'rpmb_security_out':0,'read_device_descriptor':1,'read_boot_lun_attribute':1,
    'set_boot_lun_attribute':0,'read_device_init_flag':1,'set_device_init_flag':2,
    'set_poweron_writeprotect':0,'set_purge':0,'set_writebooster':0,
    'clear_device_init_flag':0,'nop':2,
}
assert {c['name'] for c in cases}==set(expected)
fixture=args.output_dir/'requests.bin'
fixture.write_bytes(b''.join(bytes([expected[c['name']]])+bytes.fromhex(c['requestHex']) for c in cases))
source=Path(__file__).resolve().parent/'test-ufs-policy.c'
exe=args.output_dir/'test-ufs-policy'
subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-g',
                '-fsanitize=address,undefined',str(source),'-o',str(exe)],check=True)
result=subprocess.run([str(exe),str(fixture)],check=True,capture_output=True,text=True)
(args.output_dir/'result.txt').write_text(result.stdout)
print(result.stdout,end='')

#!/usr/bin/python3
"""Publish the already tested AF environment only on the qualified hardware."""
import hashlib,json,os
from pathlib import Path

def activation(kernel,serial,build_id,profile_bytes,library_bytes,base):
    profile=json.loads(profile_bytes)
    if kernel!=profile['kernel_release']:return None
    if (serial.strip()!=profile['soc_serial'] or build_id!=profile['actuator_build_id']
        or hashlib.sha256(profile_bytes).hexdigest()!='f5253b86f7387dc0434770360d0541d8d368a286d7b1d8edd291c8fc4ab3c6e3'
        or hashlib.sha256(library_bytes).hexdigest()!='fce11f9e717cd0ab11b2e5d74a92bee09c05d80d9a4aee67f49fe58615fd7da6'):
        raise ValueError('Autofocus hardware or artifact guard failed')
    if 'LIBCAMERA_CAIHONG_IFE_PIX=1' not in base:raise ValueError('Qualified hardware camera runtime absent')
    rows=[line for line in base.splitlines()if not line.startswith(('LD_LIBRARY_PATH=','PYTHONPATH=','LIBCAMERA_CAIHONG_AF_PROFILE='))]
    rows+=['LD_LIBRARY_PATH=/opt/caihong-camera-af-probe/lib','PYTHONPATH=/opt/caihong-camera-af-probe/lib/python3/dist-packages','LIBCAMERA_CAIHONG_AF_PROFILE=/opt/caihong-camera-af-probe/share/af-profile.yaml']
    return '\n'.join(rows)+'\n'

def main():
    prefix=Path('/opt/caihong-camera-af-probe');run=Path('/run/caihong-camera')
    profile_bytes=(prefix/'share/af-profile.yaml').read_bytes()
    release=os.uname().release
    if release!=json.loads(profile_bytes)['kernel_release']:
        print('Autofocus inactive on this kernel');return
    serial=Path('/sys/devices/soc0/serial_number').read_text()
    build_id=Path('/sys/module/gt9772/notes/.note.gnu.build-id').read_bytes()[16:].hex()
    text=activation(release,serial,build_id,profile_bytes,(prefix/'lib/libcamera.so.0.7.2').read_bytes(),(run/'desktop.env').read_text())
    temporary=run/'autofocus.env.tmp';temporary.write_text(text);temporary.chmod(0o644);temporary.replace(run/'desktop.env')
    print('Qualified continuous autofocus available to desktop camera clients')
if __name__=='__main__':main()

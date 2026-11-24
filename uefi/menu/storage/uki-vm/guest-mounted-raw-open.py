#!/usr/bin/env python3
"""VM-only mounted block-open experiment. Never issues a data write.

The retained identity guest establishes the exact dummy-virt fixture and block
protection before this script. The script repeats the board/serial checks and
mounts only that protected disposable partition read-only.
"""
import errno,fcntl,json,os,struct,subprocess
from pathlib import Path
assert os.uname().release=='7.3.0-camerapm'
assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0')==b'linux,dummy-virt'
assert Path('/sys/block/vda/serial').read_text().strip()=='PAD2_IDENTITY_ONLY'
strict='bdev_allow_write_mounted=0' in Path('/proc/cmdline').read_text().split()
fd=os.open('/dev/vda1',os.O_RDONLY|os.O_CLOEXEC)
def protected():assert struct.unpack('i',fcntl.ioctl(fd,0x125e,bytes(4)))[0]==1
protected();cases=['initial-effective-protection']
subprocess.run(['mount','-t','vfat','-o','ro','/dev/vda1','/boot'],check=True)
try:
    cases.append('readonly-vfat-mounted')
    try:other=os.open('/dev/vda1',os.O_RDWR|os.O_CLOEXEC)
    except OSError as error:
        assert strict and error.errno==errno.EBUSY,(strict,error)
        cases.append('mounted-raw-write-open-refused-EBUSY')
    else:
        os.close(other);assert not strict,'strict policy allowed raw write open'
        cases.append('mounted-raw-write-open-permitted-no-write-issued')
    protected()
finally:subprocess.run(['umount','/boot'],check=True)
# Disambiguate mount-policy refusal from absence of generic write-open access.
other=os.open('/dev/vda1',os.O_RDWR|os.O_CLOEXEC);os.close(other)
cases.append('unmounted-raw-write-open-permitted-no-write-issued')
protected();os.close(fd);cases.append('effective-protection-preserved')
print('PAD2_RAW_OPEN_RESULT '+json.dumps({'status':'PASS','strict_boot_option':strict,'cases':cases,'data_write_requested':False,'scope':'Actual retained kernel open/mount behavior on protected disposable VM partition; no write enablement, data writes, repair or tablet command'}),flush=True)

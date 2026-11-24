#!/usr/bin/env python3
import importlib.util,json
from pathlib import Path
s=importlib.util.spec_from_file_location('mounts',Path(__file__).with_name('inspect-esp-mounts.py'));m=importlib.util.module_from_spec(s);s.loader.exec_module(m)
ROOT='1 1 0:1 / / rw - rootfs rootfs rw\n'
ESP='20 1 8:16 / /boot ro,nosuid,nodev - vfat /dev/sda16 ro,fmask=0077\n'
cases=[]
def check(name,text,expected,phase='normal',auto=False,target='/boot'):
 r=m.audit(text,(8,16),target,phase,auto);assert r['status']==expected,(name,r)
 assert not r['update_authorized'] and not r['writes_enabled'];cases.append({'case':name,'status':r['status']})
check('normal',ROOT+ESP,'MOUNT_STATE_MATCH')
check('alias-device-name',ROOT+ESP.replace('/dev/sda16','/dev/disk/by-partuuid/example'),'MOUNT_STATE_MATCH')
check('unknown-optional-field',ROOT+ESP.replace(' - vfat',' future:42 - vfat'),'MOUNT_STATE_MATCH')
check('per-mount-rw',ROOT+ESP.replace('/boot ro,','/boot rw,'),'REFUSED')
check('superblock-rw',ROOT+ESP.replace(' ro,fmask',' rw,fmask'),'REFUSED')
check('conflicting-mode',ROOT+ESP.replace('/boot ro,','/boot ro,rw,'),'REFUSED')
check('missing-mode',ROOT+ESP.replace('/boot ro,','/boot '),'REFUSED')
check('bind-root',ROOT+ESP.replace('8:16 / /boot','8:16 /EFI /boot'),'REFUSED')
check('wrong-target',ROOT+ESP.replace('/boot ','/mnt '),'REFUSED')
check('wrong-filesystem',ROOT+ESP.replace('vfat','ext4'),'REFUSED')
check('absent',ROOT,'REFUSED')
check('bind-alias',ROOT+ESP+'21 1 8:16 / /alias ro - vfat /dev/sda16 ro\n','REFUSED')
check('stacked-wrong-device',ROOT+ESP+'21 20 8:1 / /boot ro - vfat /dev/sda1 ro\n','REFUSED')
check('nested-other-device',ROOT+ESP+'21 20 8:1 / /boot/EFI ro - vfat /dev/sda1 ro\n','REFUSED')
check('nested-same-device',ROOT+ESP+'21 20 8:16 /EFI /boot/EFI ro - vfat /dev/sda16 ro\n','REFUSED')
AUTO='10 1 0:44 / /boot rw - autofs systemd-1 rw,fd=32\n'
check('autofs-default-refused',ROOT+AUTO+ESP.replace('20 1 ','20 10 '),'REFUSED')
check('expected-autofs-shape',ROOT+AUTO+ESP.replace('20 1 ','20 10 '),'MOUNT_STATE_MATCH',auto=True)
check('autofs-wrong-parent',ROOT+AUTO+ESP,'REFUSED',auto=True)
check('autofs-wrong-source',ROOT+AUTO.replace('systemd-1','other')+ESP.replace('20 1 ','20 10 '),'REFUSED',auto=True)
check('quiescent',ROOT,'MOUNT_STATE_MATCH',phase='quiescent')
check('quiescent-mounted',ROOT+ESP,'REFUSED',phase='quiescent')
check('quiescent-automount-active',ROOT+AUTO,'REFUSED',phase='quiescent',auto=True)
check('escaped-target',ROOT+ESP.replace('/boot ',r'/boot\040files '),'MOUNT_STATE_MATCH',target='/boot files')
for name,text in [('unknown-escape',ESP.replace('/boot',r'/boot\099')),('duplicate-id',ROOT+ESP+ESP),('missing-separator',ESP.replace(' - ',' ')),('short-record','1 1 8:16 / /boot ro - vfat\n'),('invalid-device',ESP.replace('8:16','8:x')),('empty-option',ESP.replace('ro,nosuid','ro,,nosuid'))]:
 try:m.parse(text)
 except m.InvalidMountInfo:cases.append({'case':name,'status':'REJECTED_PARSE'})
 else:raise AssertionError(name)
print(json.dumps({'status':'PASS','case_count':len(cases),'cases':cases,'scope':'Synthetic mount-topology policy only; no live ESP, identities, health check or mount actions'},indent=2))

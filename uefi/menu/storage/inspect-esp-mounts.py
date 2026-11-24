#!/usr/bin/env python3
"""Read-only mount-topology prerequisite for a future live ESP updater.

Does not identify GPT, open block devices, unmount, repair or enable writes.
A match is only a current-namespace observation, never update authorization.
"""
import argparse,json,os,re,sys
from pathlib import Path

class InvalidMountInfo(ValueError):pass

def decode(field):
    # Linux seq_file path escaping, not shell/unicode escaping.
    escapes={'040':' ','011':'\t','012':'\n','134':'\\'}
    out=[];i=0
    while i<len(field):
        if field[i]=='\\':
            code=field[i+1:i+4]
            if len(code)!=3 or code not in escapes:raise InvalidMountInfo('unknown path escape')
            out.append(escapes[code]);i+=4
        else:out.append(field[i]);i+=1
    value=''.join(out)
    if '\0' in value:raise InvalidMountInfo('NUL in path')
    return value

def options(field):
    result=field.split(',')
    if not result or any(not x for x in result) or len(result)!=len(set(result)):
        raise InvalidMountInfo('invalid mount options')
    return result

def parse(text):
    if not isinstance(text,str) or len(text.encode())>4*1024*1024:raise InvalidMountInfo('mountinfo too large')
    records=[];ids=set()
    for line in text.splitlines():
        fields=line.split(' ')
        if not line or any(not f for f in fields):raise InvalidMountInfo('empty mountinfo field')
        try:split=fields.index('-')
        except ValueError:raise InvalidMountInfo('missing separator') from None
        if split<6 or len(fields)!=split+4:raise InvalidMountInfo('mountinfo field count')
        if not all(re.fullmatch('[0-9]+',fields[i]) for i in [0,1]):raise InvalidMountInfo('invalid mount id')
        mount_id,parent=int(fields[0]),int(fields[1])
        if not mount_id or mount_id in ids:raise InvalidMountInfo('duplicate/zero mount id')
        ids.add(mount_id)
        if not re.fullmatch('[0-9]+:[0-9]+',fields[2]):raise InvalidMountInfo('invalid device number')
        device=tuple(map(int,fields[2].split(':')))
        root,target=decode(fields[3]),decode(fields[4])
        if not root.startswith('/') or not target.startswith('/'):raise InvalidMountInfo('non-absolute mount path')
        records.append({'id':mount_id,'parent':parent,'device':device,'root':root,'target':target,
                        'mount_options':options(fields[5]),'optional':fields[6:split],
                        'fstype':fields[split+1],'source':decode(fields[split+2]),
                        'super_options':options(fields[split+3])})
    return records

def audit(text,device,target,phase='normal',allow_systemd_automount=False):
    if not isinstance(device,tuple) or len(device)!=2 or any(type(x)is not int or not 0<=x<=0xffffffff for x in device):raise ValueError('expected major/minor pair')
    if not isinstance(target,str) or target=='/' or not target.startswith('/') or any(x in ('','.','..') for x in target.split('/')[1:]):raise ValueError('expected normalized dedicated mount path')
    if phase not in ('normal','quiescent'):raise ValueError('unknown phase')
    records=parse(text);aliases=[r for r in records if r['device']==device]
    at=[r for r in records if r['target']==target]
    below=[r for r in records if r['target'].startswith(target+'/')]
    reasons=[]
    if below:reasons.append('nested mount hides part of ESP path')
    if phase=='quiescent':
        if aliases:reasons.append('device still mounted in this namespace')
        if at:reasons.append('mount or automount still present at target')
    else:
        if len(aliases)!=1:reasons.append('expected exactly one mount of device; aliases/bind mounts refused')
        if len(aliases)==1:
            r=aliases[0]
            if r['target']!=target or r['root']!='/':reasons.append('unexpected mount target or bind root')
            if r['fstype']!='vfat':reasons.append('expected VFAT filesystem')
            for name in ['mount_options','super_options']:
                if 'ro' not in r[name] or 'rw' in r[name]:reasons.append(name+' is not exclusively read-only')
            others=[x for x in at if x['id']!=r['id']]
            accepted=(allow_systemd_automount and len(others)==1 and others[0]['fstype']=='autofs' and
                      others[0]['source']=='systemd-1' and others[0]['root']=='/' and r['parent']==others[0]['id'])
            if others and not accepted:reasons.append('unexpected stacked mount at target')
    return {'status':'MOUNT_STATE_MATCH' if not reasons else 'REFUSED','phase':phase,
            'device_number':list(device),'target':target,'reasons':reasons,
            'matching_mounts':aliases,'target_mounts':at,'nested_mounts':below,
            'writes_enabled':False,'update_authorized':False,
            'limits':['Current mount namespace only; does not rule out mounts in other namespaces or open block-device writers',
                      'No GPT identity, block read-only flag, filesystem health, unit ownership, lock or publication qualification']}

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--device-number',required=True);p.add_argument('--target',default='/boot');p.add_argument('--phase',choices=['normal','quiescent'],default='normal');p.add_argument('--allow-systemd-automount',action='store_true');a=p.parse_args()
    if sys.platform!='linux':p.error('live observation requires Linux; no host fallback')
    if not re.fullmatch('[0-9]+:[0-9]+',a.device_number):p.error('expected major:minor from independently verified block identity')
    # The two observations detect a changed view, not a global mount lock.
    first=Path('/proc/self/mountinfo').read_text();second=Path('/proc/self/mountinfo').read_text()
    if first!=second:raise RuntimeError('mount topology changed during observation')
    r=audit(first,tuple(map(int,a.device_number.split(':'))),a.target,a.phase,a.allow_systemd_automount)
    r['namespace']=os.readlink('/proc/self/ns/mnt');r['scope']=__doc__
    print(json.dumps(r,indent=2));return 0 if r['status']=='MOUNT_STATE_MATCH' else 2
if __name__=='__main__':raise SystemExit(main())

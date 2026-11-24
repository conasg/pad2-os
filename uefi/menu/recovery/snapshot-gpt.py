#!/usr/bin/env python3
"""Read the known device's two GPT extents over recovery USB; verify saved identity."""
from pathlib import Path
import hashlib,json,socket,subprocess,sys,time
out=Path(sys.argv[1]).resolve();reference=Path(sys.argv[2]).resolve();here=Path(__file__).resolve().parent
report={}
for side,skip,count,port in [('primary',0,6,19002),('backup',61305851,5,19003)]:
 command=f"trap '' HUP; test \"$(blockdev --getro /dev/sda)\" = 1 && sh -c 'dd if=/dev/sda bs=4096 skip={skip} count={count} 2>/run/gpt-{side}.log | nc -l -p {port}' </dev/null >/run/gpt-{side}-server.log 2>&1 &"
 subprocess.run([sys.executable,str(here/'usb-shell.py'),'--command',command,'--log',str(out/f'gpt-{side}-start.txt')],check=True,capture_output=True)
 time.sleep(.3)
 with socket.create_connection(('172.16.42.1',port),timeout=10) as s:
  data=b''
  while True:
   chunk=s.recv(32768)
   if not chunk:break
   data+=chunk
   if len(data)>count*4096:raise ValueError('oversized GPT stream')
 assert len(data)==count*4096
 assert data==(reference/f'live-gpt-{side}.img').read_bytes(),'GPT changed since inspection'
 with (out/f'recovery-gpt-{side}.img').open('xb') as f:f.write(data)
 report[side]={'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest(),'matchesLiveInspection':True}
(out/'recovery-gpt-result.json').write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))

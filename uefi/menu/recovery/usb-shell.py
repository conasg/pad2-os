#!/usr/bin/env python3
"""Send one explicit command to the existing RAM recovery USB shell."""
import argparse
from pathlib import Path
import socket
import time
p=argparse.ArgumentParser();p.add_argument('--command',required=True);p.add_argument('--log',type=Path,required=True);a=p.parse_args()
with socket.create_connection(('172.16.42.1',23),timeout=5) as s:
 s.settimeout(3);s.sendall(b'\xff\xfc\x01\xff\xfc\x03\xff\xfe\x01\xff\xfe\x03');time.sleep(.2)
 try:s.recv(8192)
 except socket.timeout:pass
 s.sendall((a.command+'\r\necho PAD2_COMMAND_FINISHED\r\n').encode());data=b''
 while True:
  try:part=s.recv(16384)
  except socket.timeout:break
  if not part:break
  data+=part
  if b'\r\nPAD2_COMMAND_FINISHED\r\n' in data:break
 a.log.write_bytes(data);print(data.decode(errors='replace'))

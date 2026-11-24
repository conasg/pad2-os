#!/usr/bin/env python3
import hashlib
import importlib.util
from pathlib import Path
import tempfile

spec=importlib.util.spec_from_file_location('receiver',Path(__file__).with_name('receive-backup.py'))
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
class Stream:
    def __init__(self,data,interrupt=False):self.data=data;self.interrupt=interrupt
    def recv(self,n):
        if self.interrupt and not self.data:raise TimeoutError('test interruption')
        out=self.data[:min(n,17)];self.data=self.data[len(out):];return out
body=b'partition-fixture'*257;digest=hashlib.sha256(body).hexdigest()
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp)
    out=root/'good.img';m.receive(Stream(body),out,len(body),digest)
    assert out.read_bytes()==body and out.with_name('good.img.verified.json').exists()
    for name,stream,sha in [('short',Stream(body[:-1]),digest),('long',Stream(body+b'x'),digest),
                            ('wrong-hash',Stream(body),'0'*64),('timeout',Stream(body[:100],True),digest)]:
        p=root/(name+'.img')
        try:m.receive(stream,p,len(body),sha)
        except (ValueError,TimeoutError):pass
        else:raise AssertionError(name)
        assert not p.exists() and p.with_name(p.name+'.partial').exists()
    try:m.receive(Stream(body),out,len(body),digest)
    except FileExistsError:pass
    else:raise AssertionError('overwrite')
print('PASS: exact transfer/readback, short, oversized, checksum mismatch, interruption, overwrite refusal')

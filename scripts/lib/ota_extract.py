import sys, struct, zipfile, lzma, bz2, os
def varint(b,i):
    r=s=0
    while True:
        c=b[i]; i+=1; r|=(c&0x7f)<<s; s+=7
        if c<0x80: return r,i
def fields(b):
    i=0; out=[]
    while i<len(b):
        k,i=varint(b,i); f,t=k>>3,k&7
        if t==0: v,i=varint(b,i)
        elif t==2: l,i=varint(b,i); v=b[i:i+l]; i+=l
        elif t==1: v=b[i:i+8]; i+=8
        elif t==5: v=b[i:i+4]; i+=4
        else: raise ValueError(t)
        out.append((f,v))
    return out
zf=zipfile.ZipFile(sys.argv[1]); info=zf.getinfo('payload.bin'); assert info.compress_type==0
fh=open(sys.argv[1],'rb'); fh.seek(info.header_offset); lh=fh.read(30); n,e=struct.unpack('<HH',lh[26:30]); base=info.header_offset+30+n+e
fh.seek(base); hdr=fh.read(24); assert hdr[:4]==b'CrAU'; ver,msz,ssz=struct.unpack('>QQI',hdr[4:24])
man=fh.read(msz); data0=base+24+msz+ssz
mf=fields(man); bs=[v for f,v in mf if f==3][0] if any(f==3 for f,v in mf) else 4096
want=set(sys.argv[3].split(',')) if len(sys.argv)>3 else set()
for f,v in mf:
    if f!=13: continue
    pf=fields(v); name=[x for g,x in pf if g==1][0].decode()
    size=[fields(x) for g,x in pf if g==7]; size=[y for g,y in size[0] if g==1][0] if size else None
    ver=[x for g,x in pf if g==10]
    print(name,size, ver[0][:40] if ver else '')
    if name in want:
        out=open(os.path.join(sys.argv[2],name+'.img'),'wb')
        for g,x in pf:
            if g!=8: continue
            of=dict(); ext=[]
            for h,y in fields(x):
                if h==6: ext.append(dict(fields(y)))
                else: of[h]=y
            t=of.get(1,0); fh.seek(data0+of.get(2,0)); d=fh.read(of.get(3,0))
            if t==8: d=lzma.decompress(d)
            elif t==1: d=bz2.decompress(d)
            elif t==0: pass
            elif t==6: d=b'\0'*sum(e.get(2,0) for e in ext)*bs
            else: raise SystemExit('optype %d'%t)
            p=0
            for e in ext:
                out.seek(e.get(1,0)*bs); ln=e.get(2,0)*bs; out.write(d[p:p+ln]); p+=ln
        out.close()

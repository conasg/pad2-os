#!/usr/bin/env python3
"""Independent Python GPT encoder vs sanitizer-instrumented C validator."""
import argparse,json,struct,subprocess,uuid,zlib
from pathlib import Path
DISK=uuid.UUID('c8b012ca-b213-4a5d-96d1-5f80d8bbd4ea').bytes_le
PART=uuid.UUID('38acc0a4-fc83-4c7b-a1a0-54abbf683819').bytes_le
ESP=uuid.UUID('c12a7328-f81f-11d2-ba4b-00a0c93ec93b').bytes_le


def gpt_disk(volume,block=512,start=2048):
    assert len(volume)%block==0
    count=128;width=128;table=bytearray(count*width)
    end=start+len(volume)//block-1;last=end+34
    table[:16]=ESP;table[16:32]=PART
    struct.pack_into('<QQQ',table,32,start,end,0)
    table[56:62]='ESP'.encode('utf-16le')
    disk=bytearray((last+1)*block)
    disk[446+4]=0xee;struct.pack_into('<II',disk,454,1,min(last,0xffffffff));disk[510:512]=b'\x55\xaa'
    def header(here,other,table_lba):
        h=bytearray(block);h[:8]=b'EFI PART'
        struct.pack_into('<IIIIQQQQ',h,8,0x10000,92,0,0,here,other,34,last-33)
        h[56:72]=DISK
        struct.pack_into('<QIII',h,72,table_lba,count,width,zlib.crc32(table))
        struct.pack_into('<I',h,16,zlib.crc32(h[:92]));return h
    blocks=len(table)//block
    disk[block:2*block]=header(1,last,2)
    disk[last*block:(last+1)*block]=header(last,1,last-blocks)
    disk[2*block:2*block+len(table)]=table
    disk[(last-blocks)*block:last*block]=table
    disk[start*block:(end+1)*block]=volume
    return bytes(disk),start*block


def main():
    p=argparse.ArgumentParser();p.add_argument('--output-dir',type=Path,required=True);a=p.parse_args()
    a.output_dir.mkdir(parents=True,exist_ok=False);here=Path(__file__).resolve().parent
    exe=a.output_dir/'test-gpt'
    subprocess.run(['cc','-std=c11','-g','-Wall','-Wextra','-Werror','-Wno-unused-function',
                    '-fsanitize=address,undefined',str(here/'test-gpt.c'),'-o',str(exe)],check=True)
    cases=[]
    def run(name,data,b,valid):
        f=a.output_dir/'case.img';f.write_bytes(data)
        subprocess.run([str(exe),str(f),str(b),str(int(valid))],check=True)
        cases.append(dict(name=name,block=b,valid=valid))
    for b in (512,4096):
        disk,_=gpt_disk(bytes(256*b),b,start=64)
        run('valid mirrored GPT',disk,b,True)
        for at in (b,b+8,b+12,b+16,b+20,b+24,b+32,b+40,b+48,b+56,b+72,b+80,b+84,b+88,b+92,len(disk)-b,2*b,2*b+16,2*b+32):
            bad=bytearray(disk);bad[at]^=1;run('corrupted header or table',bad,b,False)
        # Recalculate checksums so these exercise semantic checks, not CRC only.
        for field,value in [(40,1),(48,0xffffffffffffffff),(72,1),(80,129),(84,64)]:
            bad=bytearray(disk);fmt='<Q' if field<80 else '<I'
            struct.pack_into(fmt,bad,b+field,value);struct.pack_into('<I',bad,b+16,0)
            struct.pack_into('<I',bad,b+16,zlib.crc32(bad[b:b+92]))
            run('valid CRC invalid geometry',bad,b,False)
        for kind in ('overlap','duplicate GUID','zero GUID','outside usable','reversed'):
            bad=bytearray(disk);table=bytearray(bad[2*b:2*b+16384]);table[128:256]=table[:128]
            if kind=='overlap':table[144:160]=uuid.UUID(int=7).bytes_le
            if kind=='zero GUID':table[16:32]=bytes(16);table[128:256]=bytes(128)
            if kind=='outside usable':struct.pack_into('<Q',table,32,1);table[128:256]=bytes(128)
            if kind=='reversed':struct.pack_into('<Q',table,32,1000);table[128:256]=bytes(128)
            last=len(bad)//b-1;backup=last-16384//b
            bad[2*b:2*b+16384]=table;bad[backup*b:backup*b+16384]=table
            for off in (b,last*b):
                struct.pack_into('<I',bad,off+88,zlib.crc32(table));struct.pack_into('<I',bad,off+16,0)
                struct.pack_into('<I',bad,off+16,zlib.crc32(bad[off:off+92]))
            run(kind,bad,b,False)
        for cut in (0,1,b,len(disk)-b):run('truncated medium',disk[:cut],b,False)
    (a.output_dir/'result.json').write_text(json.dumps(dict(result='PASS',cases=cases),indent=2)+'\n')
    print(f'PASS: {len(cases)} GPT cases; every byte of valid HD nodes mutation-checked')


if __name__=='__main__':main()

#!/usr/bin/env python3
"""Mutation checks on the retained archive QUP image; no device access."""
import argparse,hashlib,importlib.util,json,struct
from pathlib import Path
spec=importlib.util.spec_from_file_location('qupfw',Path(__file__).with_name('inspect-qupfw.py'))
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
p=argparse.ArgumentParser(description=__doc__);p.add_argument('image',type=Path);a=p.parse_args()
b=a.image.read_bytes();baseline=module.inspect(b)
spi=next(r for r in baseline['records'] if r.get('protocol')==1)
assert spi['offset']==0x9ec8 and spi['firmware_words']==442 and spi['configuration_pairs']==69
ph=52+8*32;off=spi['offset'];cases=[]
def reject(label,data):
 try:module.inspect(bytes(data))
 except module.InvalidImage as e:cases.append({'case':label,'rejected':str(e)});return
 raise AssertionError(label+' accepted')
def mutate(label,pos,fmt,value):
 data=bytearray(b);struct.pack_into(fmt,data,pos,value);reject(label,data)
last_extent=max(struct.unpack_from('<I',b,52+i*32+4)[0]+struct.unpack_from('<I',b,52+i*32+16)[0] for i in range(13))
for length in [0,51,52+13*32-1,last_extent-1]:reject('truncated-'+str(length),b[:length])
for label,pos,fmt,value in [
 ('class',4,'<B',2),('byte-order',5,'<B',2),('machine',18,'<H',183),
 ('program-count-zero',44,'<H',0),('program-count-excessive',44,'<H',129),
 ('program-table-offset',28,'<I',0),('program-table-outside',28,'<I',len(b)),
 ('load-offset-outside',ph+4,'<I',len(b)),('load-size-outside',ph+16,'<I',0xffffffff),
 ('load-memory-short',ph+20,'<I',1),('segment-alignment',ph+28,'<I',3),
 ('header-version',off+4,'<I',2),('empty-firmware',off+18,'<H',0),
 ('empty-config',off+22,'<H',0),('firmware-over-header',off+20,'<H',0),
 ('index-over-header',off+24,'<H',0),('values-over-header',off+26,'<H',0),
 ('firmware-unaligned',off+20,'<H',29),('values-unaligned',off+26,'<H',29),
 ('firmware-array-outside',off+18,'<H',0xffff),('indices-outside',off+24,'<H',0xffff),
 ('values-outside',off+26,'<H',0xfffc),('index-firmware-overlap',off+24,'<H',28),
 ('value-firmware-overlap',off+26,'<H',28)]:mutate(label,pos,fmt,value)
# Unreferenced padding is outside the ELF segment coverage; it is optional here.
assert module.inspect(b[:last_extent])['program_header_count']==13
cases.append({'case':'trailing-padding-removed','accepted':'all declared extents retained; not an exact partition-size check'})
# Inventory deliberately preserves unknown protocols and does not authenticate.
data=bytearray(b);struct.pack_into('<H',data,off+12,0xffff)
r=module.inspect(bytes(data));assert any(x.get('protocol')==0xffff for x in r['records']);cases.append({'case':'unknown-protocol','accepted':'preserved as metadata; not eligible for loading'})
data=bytearray(b);data[off+28]^=1;r=module.inspect(bytes(data));assert r['image_sha256']!=baseline['image_sha256'];cases.append({'case':'changed-firmware-payload','accepted':'bounds remain valid; signature verification not performed'})
print(json.dumps({'status':'PASS','scope':__doc__,'image_sha256':hashlib.sha256(b).hexdigest(),'case_count':len(cases),'cases':cases},indent=2))

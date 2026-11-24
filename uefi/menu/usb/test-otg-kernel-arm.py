#!/usr/bin/env python3
"""Replay retained Android OTG request construction at two bases; no hardware.
Only original instructions construct the request. Kernel helpers and transport
are modeled; GPIO route is rejected at its first helper. This proves packet ABI,
not power effects, charging state or usable UEFI handoff.
"""
import argparse,hashlib,json,struct
from pathlib import Path
from unicorn import Uc,UC_ARCH_ARM64,UC_MODE_ARM,UC_HOOK_CODE
from unicorn.arm64_const import *
p=argparse.ArgumentParser();p.add_argument('module',type=Path);a=p.parse_args();b=a.module.read_bytes()
assert hashlib.sha256(b).hexdigest()=='d08e450e8d793ae26b8048c80fca33a61dc79212e7c0286f45a5fb2919577c8f'
s=[struct.unpack_from('<IIQQQQIIQQ',b,struct.unpack_from('<Q',b,40)[0]+i*64) for i in range(struct.unpack_from('<H',b,60)[0])]
t=next(t for t in s if t[1]==2);st=s[t[6]];names=b[st[4]:st[4]+st[5]];sy=[]
for off in range(t[4],t[4]+t[5],24):
 n,info,other,idx,val,size=struct.unpack_from('<IBBHQQ',b,off)
 sy.append((names[n:names.find(b'\0',n)].decode(),idx,val,size))
byname={v[0]:v for v in sy if v[0]};rows=[]
for base in (0x40000000,0x140000000):
 for name,prop in [('oplus_chg_8350_otg_boost_enable',(24,19)),('oplus_chg_8350_set_otg_switch_status',(18,13)),('oplus_otg_init_status_func',(17,12)),('oplus_chg_8350_get_otg_switch_status',(18,13)),('oplus_chg_8350_set_typec_mode',(22,17)),('oplus_chg_8350_get_typec_mode',(22,17)),('oplus_chg_8350_get_hw_detect',(21,16)),('oplus_chg_8350_get_power_role',(71,126)),('battery_chg_subsys_up_work',(0,0)),('qpnp_get_prop_charger_voltage_now',(1,1))]:
  for variant in (0,1):
   for value in (0,1):
    if name in ('oplus_otg_init_status_func','battery_chg_subsys_up_work','qpnp_get_prop_charger_voltage_now') and value==0:continue
    fn=byname[name];text=s[fn[1]];blob=bytearray(b[text[4]:text[4]+text[5]])
    u=Uc(UC_ARCH_ARM64,UC_MODE_ARM);u.mem_map(base,0x1000000);u.mem_map(0,0x1000)
    externs={};globals_={};next_global=0x600000;next_stub=0x700000
    for rel in s:
     if rel[1]!=4 or rel[7]!=fn[1]:continue
     for off in range(rel[4],rel[4]+rel[5],24):
      at,info,add=struct.unpack_from('<QQq',b,off)
      if not fn[2]<=at<fn[2]+fn[3]:continue
      kind=info&0xffffffff;symbol=sy[info>>32];key=symbol[0] or 'section-'+str(symbol[1])+'-'+str(add)
      word=struct.unpack_from('<I',blob,at)[0]
      if kind==283:
       externs[base+next_stub]=key;delta=next_stub-at;word=0x94000000|((delta//4)&0x3ffffff);next_stub+=4
      else:
       if key not in globals_:globals_[key]=base+next_global;next_global+=0x1000
       target=globals_[key]
       if kind==275:
        delta=((target&~4095)-((base+at)&~4095))//4096;word=(word&~0x60ffffe0)|((delta&3)<<29)|(((delta>>2)&0x7ffff)<<5)
       elif kind in (277,285,286):
        scale=0 if kind==277 else 2 if kind==285 else 3
        word=(word&~0x003ffc00)|(((target&4095)>>scale)<<10)
       else:raise AssertionError(('unmodeled relocation',kind))
      struct.pack_into('<I',blob,at,word)
    u.mem_write(base,bytes(blob))
    for key in ('qcom_typec_port_role','usb_prop_map'):
     if key in globals_:
      sym=byname[key];section=s[sym[1]];u.mem_write(globals_[key],b[section[4]+sym[2]:section[4]+sym[2]+sym[3]])
    device=base+0x800000;ic=base+0x810000;dev=base+0x820000;packets=[]
    def q(at,v):u.mem_write(at,struct.pack('<Q',v))
    def w(at,v):u.mem_write(at,struct.pack('<I',v))
    q(ic+8,dev);q(dev+152,device);w(device+272,0x300);w(device+672,0x33);w(device+268,0x301);w(device+668,0x32)
    u.mem_write(device+5959,bytes([variant]));w(device+10688,0)
    if 'g_bcdev' in globals_:q(globals_['g_bcdev'],device)
    usbmap=byname['usb_prop_map'];section=s[usbmap[1]];u.mem_write(base+0x840000,b[section[4]+usbmap[2]:section[4]+usbmap[2]+usbmap[3]]);q(device+648,base+0x840000);w(device+664,78)
    def ret(v=0):u.reg_write(UC_ARM64_REG_X0,v);u.reg_write(UC_ARM64_REG_PC,u.reg_read(UC_ARM64_REG_LR))
    def hook(uc,pc,size,data):
     if pc==base+byname['battery_chg_write'][2]:
      assert u.reg_read(UC_ARM64_REG_X0)==device,(name,hex(u.reg_read(UC_ARM64_REG_X0)),hex(device))
      n=u.reg_read(UC_ARM64_REG_X2);assert n==(28 if name=='battery_chg_subsys_up_work' else 24)
      packet=list(struct.unpack('<'+str(n//4)+'I',u.mem_read(u.reg_read(UC_ARM64_REG_X1),n)));packets.append(packet);u.emu_stop()
     elif pc in externs:
      assert externs[pc] not in ('__stack_chk_fail',),'stack guard failed'
      ret()
     elif pc in (base+byname['oplus_set_otg_boost_en_val'][2],base+byname['oplus_set_otg_ovp_en_val'][2]):raise AssertionError('unexpected GPIO route')
    u.hook_add(UC_HOOK_CODE,hook)
    u.reg_write(UC_ARM64_REG_X0,device+1368 if name=='oplus_otg_init_status_func' else device+792 if name=='battery_chg_subsys_up_work' else device if name=='qpnp_get_prop_charger_voltage_now' else ic)
    u.reg_write(UC_ARM64_REG_X1,value);u.reg_write(UC_ARM64_REG_SP,base+0xff0000);u.reg_write(UC_ARM64_REG_LR,base+0xfe0000)
    u.emu_start(base+fn[2],base+0xfe0000,count=10000)
    get='_get_' in name or name=='qpnp_get_prop_charger_voltage_now';opcode=(0x301 if variant else 0x32) if get else (0x300 if variant else 0x33)
    expected=[0x800a,1,0x32 if name=='qpnp_get_prop_charger_voltage_now' else opcode,0,prop[variant],0 if get else value]
    if name=='battery_chg_subsys_up_work':expected=[0x800a,2,4,0,0,0,0]
    assert packets==[expected],(name,variant,value,packets,expected)
    rows.append({'base':hex(base),'function':name,'soccp':variant,'packet':packets[0]})
print(json.dumps({'status':'PASS','scope':__doc__,'moduleSHA256':hashlib.sha256(b).hexdigest(),'cases':rows},indent=2))

#!/usr/bin/env python3
"""Replay pinned native clock lookup; model BSP metadata, allocation and logging only.

No native initialization, clock enable/disable, MMIO or physical hardware is run.
The actual public wrapper, dispatcher, class lookup, string comparison and client
tracking bodies execute from the PE image after its real relocations are applied.
"""
import argparse, hashlib, json, struct, uuid
from pathlib import Path
import pefile
from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
from unicorn.arm64_const import (UC_ARM64_REG_PC, UC_ARM64_REG_SP,
    UC_ARM64_REG_LR, UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2)

DIGEST = '70de2caedee82d958e4fdea573e05708cf4e4087dea2ebe07d0c81ecd596e4bb'
ERR = 1 << 63
NAMES = [b'gcc_qupv3_wrap_1_m_ahb_clk', b'gcc_qupv3_wrap_1_s_ahb_clk',
         b'gcc_qupv3_wrap1_s4_clk']

def run(image, base, scenario):
    pe = pefile.PE(data=image)
    pe.relocate_image(base)
    mapped = pe.get_memory_mapped_image()
    u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    u.mem_map(base, 0x80000)
    u.mem_write(base, mapped)
    def q(o, v): u.mem_write(base + o, struct.pack('<Q', v))
    def w(o, v): u.mem_write(base + o, struct.pack('<I', v))
    def getq(o): return struct.unpack('<Q', u.mem_read(base + o, 8))[0]
    q(0x35818, base + 0x50000)  # modeled BSP metadata
    q(0x35728, 0 if scenario == 'null-native-client' else base + 0x51000)
    q(0x50020, base + 0x52000)
    w(0x50028, len(NAMES))
    for i, name in enumerate(NAMES):
        q(0x52000 + 104*i, base + 0x53000 + 128*i)
        u.mem_write(base + 0x53000 + 128*i, name + b'\0')
    index = {'first': 0, 'middle': 1}.get(scenario, 2)
    name = b'not_a_real_pad2_clock' if scenario == 'not-found' else NAMES[index]
    u.mem_write(base + 0x54000, name + b'\0')
    q(0x54ff8, 0x1122334455667788)
    q(0x55000, 0xaaaaaaaaaaaaaaaa if scenario == 'output-width' else 0)
    # The width case proves the native result overwrites all eight bytes;
    # ordinary diagnostic callers must initialize output even on success.
    q(0x55008, 0x8877665544332211)
    record_link = 0x52000 + 104*index + 0x50
    if scenario == 'existing-client':
        q(record_link, base + 0x56000)
        q(0x56008, base + 0x51000)
    if scenario == 'stub-global':
        u.mem_write(base + 0x5006d, b'\x08')
    allocations, logs = [], []
    def hook(uc, pc, size, data):
        if pc == base + 0x70000:
            uc.emu_stop()
        elif pc == base + 0x3928:  # native allocator boundary
            assert uc.reg_read(UC_ARM64_REG_X0) == 24
            allocations.append(24)
            if scenario == 'allocation-failure':
                uc.reg_write(UC_ARM64_REG_X0, 1)
            else:
                assert len(allocations) == 1
                uc.mem_write(uc.reg_read(UC_ARM64_REG_X1),
                             struct.pack('<Q', base + 0x56000))
                uc.reg_write(UC_ARM64_REG_X0, 0)
            uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_LR))
        elif pc == base + 0x3974:  # native log boundary, no hardware
            logs.append(uc.reg_read(UC_ARM64_REG_X0))
            uc.reg_write(UC_ARM64_REG_X0, 0)
            uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_LR))
    u.hook_add(UC_HOOK_CODE, hook)
    before = bytes(u.mem_read(base, 0x80000))
    statuses = []
    for repeat in range(2 if scenario == 'repeat' else 1):
        for r, v in [(UC_ARM64_REG_SP, base + 0x7f000),
                     (UC_ARM64_REG_LR, base + 0x70000),
                     (UC_ARM64_REG_X0, base + 0x20108),
                     (UC_ARM64_REG_X1, 0 if scenario == 'null-name' else base + 0x54000),
                     (UC_ARM64_REG_X2, 0 if scenario == 'null-output' else base + 0x55000)]:
            u.reg_write(r, v)
        u.emu_start(base + 0x14dc, base + 0x70004, count=10000)
        assert u.reg_read(UC_ARM64_REG_PC) == base + 0x70000
        statuses.append(u.reg_read(UC_ARM64_REG_X0))
    expected = {'not-found': ERR|14, 'allocation-failure': ERR|14,
                'null-name': ERR|2, 'null-output': ERR|2,
                'null-native-client': ERR|2}.get(scenario, 0)
    assert statuses == [expected]*len(statuses), (scenario, statuses)
    found = scenario not in ['not-found', 'null-name', 'null-output',
                             'null-native-client', 'stub-global', 'allocation-failure']
    assert getq(0x55000) == (0x10000 + index if found else 0)
    assert getq(0x54ff8) == 0x1122334455667788
    assert getq(0x55008) == 0x8877665544332211
    should_allocate = (found and scenario != 'existing-client') or scenario == 'allocation-failure'
    assert len(allocations) == int(should_allocate)
    if found and scenario != 'allocation-failure':
        assert getq(record_link) == base + 0x56000
        assert getq(0x56008) == base + 0x51000
    after = bytes(u.mem_read(base, 0x80000))
    changed = [i for i, (a,b) in enumerate(zip(before,after)) if a != b]
    # Actual wrapper/class bodies may change stack, output, and client tracking.
    # No write to PE sections, BSP fields, clock settings or unrelated memory.
    allowed = [(0x55000, 0x55008), (0x56000, 0x56018),
               (record_link, record_link+8), (0x7e000, 0x7f000)]
    assert all(any(lo <= i < hi for lo, hi in allowed) for i in changed)
    return dict(base=hex(base), scenario=scenario, statuses=[hex(x) for x in statuses],
                output=hex(getq(0x55000)), allocations=len(allocations),
                logs=len(logs), changed_bytes=len(changed))

def main():
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument('image',type=Path)
    args=a.parse_args(); image=args.image.read_bytes()
    assert hashlib.sha256(image).hexdigest()==DIGEST
    pe=pefile.PE(data=image)
    assert pe.FILE_HEADER.Machine==0xaa64
    assert str(uuid.UUID(bytes_le=pe.get_data(0x20068,16)))=='241afae6-885f-4f6c-a7ea-c28eab79c3e5'
    assert struct.unpack('<QQ',pe.get_data(0x20108,16))==(0x1000a,0x14dc)
    scenarios=['first','middle','last','output-width','repeat','existing-client','not-found',
               'allocation-failure','null-name','null-output','null-native-client','stub-global']
    results=[run(image,base,s) for base in [0x40000000,0x80000000,0x140000000] for s in scenarios]
    print(json.dumps(dict(status='PASS',scope=__doc__,image_sha256=DIGEST,
                         cases=results,case_count=len(results)),indent=2))
if __name__=='__main__':main()

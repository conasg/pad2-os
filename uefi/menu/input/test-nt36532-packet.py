#!/usr/bin/env python3
"""Compile the packet decoder against unchanged pinned OEM decoding functions.

Only ordinary C/kernel context is modeled. This does not run a SPI transaction,
prove the installed kernel source identity, or qualify controller event timing.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess


def sha(data):
    return hashlib.sha256(data).hexdigest()


def between(source, start, end):
    at = source.index(start + '\n{')
    stop = source.index(end, at)
    return source[at:stop].strip() + '\n'


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--driver', type=Path, required=True)
    p.add_argument('--driver-header', type=Path, required=True)
    p.add_argument('--common-header', type=Path, required=True)
    p.add_argument('--output-dir', type=Path, required=True)
    p.add_argument('--cc', default='clang')
    a = p.parse_args()
    pins = {
        'driver': 'baa1ed55ec32f647907559bbfaa7b9590df05bb552a92af88bc75f3ff97105aa',
        'driver_header': '2987382e130662dfff02713dff453d8f71b24dec48baee70707323fa1c37d394',
        'common_header': '265857b2064d23881bfa0a89d89052831295527ed7b016cef2080f06c872695a',
    }
    for key, pin in pins.items():
        assert sha(getattr(a, key).read_bytes()) == pin, key
    source = a.driver.read_text()
    high = between(source, 'static int nvt_get_touch_points_high_reso(void *chip_data, struct point_info *points, int max_num)',
                   '\nstatic int nvt_get_touch_points(void')
    checksum = between(source, 'static int32_t nvt_ts_point_data_checksum(uint8_t *buf, uint8_t length)',
                       '\nstatic int nvt_get_touch_points_high_reso(')
    pen_checksum = between(source, 'static int32_t nvt_ts_pen_data_checksum(uint8_t *buf, uint8_t length)',
                           '\nstatic int32_t nvt_ts_point_data_checksum(')
    common = a.common_header.read_text()
    at = common.index('struct point_info {')
    point = common[at:common.index('\n};', at) + 3]
    defines = []
    for name in ('STATUS_FINGER_ENTER', 'STATUS_FINGER_MOVING', 'STATUS_FINGER_PALM', 'STATUS_FINGER_HOLD'):
        match = re.search(r'^#define\s+' + name + r'\s+(0x[0-9a-fA-F]+)', a.driver_header.read_text(), re.M)
        assert match
        defines.append('#define ' + name + ' ' + match.group(1))
    prefix = '''/* SPDX-License-Identifier: GPL-2.0-only
 * Unchanged function/point-structure excerpts from pinned Oplus public source.
 * Shim context and wrappers below exist solely for this host comparison. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#define TPD_INFO(...) ((void)0)
#define CANCLE_TP 1
typedef int touch_area;
struct touchpanel_data { int pen_mode_tp_state; };
struct chip_data_nt36523 {
 uint8_t point_data[122];
 unsigned long irq_timer;
 struct touchpanel_data *ts;
};
static unsigned long jiffies;
'''
    suffix = '''
int Pad2NtReference(const uint8_t *p,uint16_t *x,uint16_t *y,uint8_t *w){
 struct touchpanel_data ts={0};struct chip_data_nt36523 chip={0};
 struct point_info points[10]={0};chip.ts=&ts;memcpy(chip.point_data,p,121);
 int mask=nvt_get_touch_points_high_reso(&chip,points,10);
 for(unsigned i=0;i<10;i++){x[i]=points[i].x;y[i]=points[i].y;w[i]=points[i].width_major;}
 return mask;
}
int Pad2NtReferenceChecksum(const uint8_t *p){return nvt_ts_point_data_checksum((uint8_t *)p,65);}
int Pad2NtReferencePenChecksum(const uint8_t *p){return nvt_ts_pen_data_checksum((uint8_t *)p+66,14);}
'''
    out = a.output_dir
    out.mkdir(parents=True, exist_ok=False)
    reference = out / 'reference.c'
    reference.write_text(prefix + point + '\n' + '\n'.join(defines) + '\n' + high + checksum + pen_checksum + suffix)
    here = Path(__file__).resolve().parent
    for name in ('Pad2Nt36532Packet.h', 'Pad2TouchPolicy.h', 'test-nt36532-packet.c', 'test-nt36532-packet.py'):
        shutil.copyfile(here / name, out / name)
    binary = out / 'test-packet'
    flags = [a.cc, '-std=c11', '-g', '-O1', '-Wall', '-Wextra', '-Werror',
             '-fsanitize=address,undefined', '-fno-sanitize-recover=all']
    # Keep the unchanged legacy sprintf warning visible on Apple headers. This
    # exception applies only to the extracted reference, never production code.
    commands = [flags + ['-Wno-error=deprecated-declarations', '-c', str(reference), '-o', str(out / 'reference.o')],
                flags + [str(out / 'test-nt36532-packet.c'), str(out / 'reference.o'), '-o', str(binary)]]
    compile_logs = []
    for command in commands:
        result = subprocess.run(command, text=True, capture_output=True)
        compile_logs.append(result.stdout + result.stderr)
        (out / 'compile.log').write_text('\n'.join(compile_logs))
        if result.returncode:
            (out / 'failure.json').write_text(json.dumps({'phase': 'compile', 'returncode': result.returncode, 'command': command}, indent=2) + '\n')
            raise RuntimeError(result.stderr)
    run = subprocess.run([str(binary.resolve())], text=True, capture_output=True)
    (out / 'run.log').write_text(run.stdout + run.stderr)
    if run.returncode:
        (out / 'failure.json').write_text(json.dumps({'phase': 'run', 'returncode': run.returncode}, indent=2) + '\n')
        raise RuntimeError(run.stdout + run.stderr)
    assert '20000 differential' in run.stdout and '632 protected-bit' in run.stdout
    version = subprocess.run([a.cc, '--version'], check=True, text=True, capture_output=True).stdout
    report = {'state': 'PASS: packet logic only; no transport/controller/menu hardware qualification',
              'result': run.stdout.strip(), 'compiler': version, 'commands': commands,
              'sanitizers': ['address', 'undefined'], 'inputSHA256': pins,
              'referenceHighResolutionFunctionSHA256': sha(high.encode()),
              'referenceChecksumFunctionSHA256': sha(checksum.encode()),
              'referencePenChecksumFunctionSHA256': sha(pen_checksum.encode()),
              'executedSourceSHA256': {name: sha((out / name).read_bytes()) for name in
                  ('reference.c', 'Pad2Nt36532Packet.h', 'Pad2TouchPolicy.h', 'test-nt36532-packet.c', 'test-nt36532-packet.py')},
              'limits': ['Synthetic packets, not captured controller traffic',
                         'F1 selection and release encoding require live identification/event capture',
                         'Cancellation of FOD/palm/hold is deliberately stricter than OEM contact extraction',
                         'No SPI, controller firmware initialization, EFI pointer publication or menu integration executed']}
    (out / 'qualification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()

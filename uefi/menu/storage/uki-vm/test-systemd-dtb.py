#!/usr/bin/env python3
"""Check actual extracted DTB helper/caller blocks, including original control."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
typedef uint64_t EFI_STATUS;
#define EFI_SUCCESS 0ULL
#define EFI_DEVICE_ERROR 0x8000000000000007ULL
#define EFI_OUT_OF_RESOURCES 0x8000000000000009ULL
enum {UNIFIED_SECTION_DTBAUTO,UNIFIED_SECTION_DTB,_UNIFIED_SECTION_MAX};
typedef unsigned UnifiedSection;
typedef struct {size_t memory_offset,memory_size;} PeSectionVector;
typedef struct {void *ImageBase;} EFI_LOADED_IMAGE_PROTOCOL;
struct devicetree_state {unsigned unused;};
#define PE_SECTION_VECTOR_IS_SET(s) ((s)->memory_size != 0)
static uint8_t Image[32];static unsigned Calls,Logs,Addons;static const void *Seen;static size_t SeenSize;
static EFI_STATUS Injected;
static EFI_STATUS devicetree_install_from_memory(struct devicetree_state *s,const void *data,size_t size){assert(s);Calls++;Seen=data;SeenSize=size;return Injected;}
static EFI_STATUS log_error_status(EFI_STATUS s,const char *message,...){assert(message);Logs++;return s;}
static void install_addon_devicetrees(struct devicetree_state *s,void *addons,unsigned count,bool *measured){assert(s&&!addons&&!count&&measured);Addons++;}
@HELPER@
static EFI_STATUS step(EFI_LOADED_IMAGE_PROTOCOL *loaded_image,const PeSectionVector *sections){
 struct devicetree_state dt_state={0};void *dt_addons=NULL;unsigned n_dt_addons=0;bool parameters_measured=false;EFI_STATUS err=EFI_SUCCESS;
@CALLER@
 return err;
}
int main(void){
 EFI_LOADED_IMAGE_PROTOCOL loaded={Image};unsigned cases=0;
 for(unsigned select=0;select<4;select++)for(unsigned fault=0;fault<3;fault++){
  Calls=Logs=Addons=0;Seen=NULL;SeenSize=0;Injected=fault==0?EFI_SUCCESS:fault==1?EFI_DEVICE_ERROR:EFI_OUT_OF_RESOURCES;
  PeSectionVector sections[_UNIFIED_SECTION_MAX]={{0}};
  if(select&1)sections[UNIFIED_SECTION_DTB]=(PeSectionVector){3,5};
  if(select&2)sections[UNIFIED_SECTION_DTBAUTO]=(PeSectionVector){8,7};
  EFI_STATUS expected=select?Injected:EFI_SUCCESS,status=step(&loaded,sections);
  assert(status==expected);assert(Calls==(select?1u:0u));assert(Logs==(select&&fault?1u:0u));
  assert(Addons==(expected==EFI_SUCCESS?1u:0u));
  if(select)assert(Seen==Image+((select&2)?8:3)&&SeenSize==((select&2)?7u:5u));
  cases++;
 }
 printf("PASS: %u extracted helper/caller cases; failure prevents further boot preparation\n",cases);
}
'''


def blocks(text):
    start = text.index('static ', text.index('static void install_embedded_devicetree(') if 'static void install_embedded_devicetree(' in text else text.index('static EFI_STATUS install_embedded_devicetree('))
    helper = text[start:text.index('\nstatic void load_all_addons(', start)]
    start = text.index('        /* First load the base device tree,')
    start = text.index('\n', start) + 1
    end = text.index('\n', text.index('        install_addon_devicetrees(', start))
    return helper, text[start:end]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    script = Path(__file__).resolve().parent.parent / 'patch-systemd-dtb.py'
    spec = importlib.util.spec_from_file_location('patch_dtb', script)
    patcher = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(patcher)
    original = a.source.read_bytes()
    patched = patcher.patch(original)
    a.output.mkdir(parents=True, exist_ok=False)
    reports = []
    for label, source in (('patched', patched), ('original-control', original)):
        helper, caller = blocks(source.decode())
        c = a.output / (label + '.c')
        c.write_text(HARNESS.replace('@HELPER@', helper).replace('@CALLER@', caller))
        exe = a.output / label
        subprocess.run(['clang', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                        '-g', str(c), '-o', str(exe)], check=True)
        run = subprocess.run([str(exe)], text=True, capture_output=True)
        (a.output / (label + '.log')).write_text(run.stdout + run.stderr)
        if label == 'patched':
            assert run.returncode == 0, run.stderr
        else:
            assert run.returncode != 0 and 'status==expected' in run.stderr, 'Original negative control did not fail as expected'
        reports.append({'source': label, 'returncode': run.returncode,
                        'expected': 'all 12 cases pass' if label == 'patched' else 'original fails propagated-status assertion'})
    (a.output / 'result.json').write_text(json.dumps({'status': 'PASS', 'cases': 12,
        'source_sha256': hashlib.sha256(original).hexdigest(), 'patched_sha256': hashlib.sha256(patched).hexdigest(),
        'runs': reports, 'scope': __doc__, 'limits': 'Extracted helper and caller block, mocked installation/logging; whole binary and real EFI VM qualification still required'}, indent=2) + '\n')
    print('PASS: 12 patched helper/caller cases; original control fails error-propagation check as expected')


if __name__ == '__main__':
    main()

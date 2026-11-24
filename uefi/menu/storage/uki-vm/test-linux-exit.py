#!/usr/bin/env python3
"""Compile the pinned upstream Linux EFI exit function unchanged with mocks.

Checks control flow, refreshed-map processing, and bounded-retry failures.
This is source-reference evidence, not exact kernel binary or hardware proof.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
typedef uint64_t efi_status_t;
#define EFI_SUCCESS 0ULL
#define EFI_INVALID_PARAMETER 0x8000000000000002ULL
#define EFI_BUFFER_TOO_SMALL 0x8000000000000005ULL
#define EFI_DEVICE_ERROR 0x8000000000000007ULL
#define EFI_OUT_OF_RESOURCES 0x8000000000000009ULL
struct efi_boot_memmap {unsigned long map_size,desc_size;uint32_t desc_ver;unsigned long map_key,buff_size;uint8_t map[1536];};
typedef efi_status_t (*efi_exit_boot_map_processing)(struct efi_boot_memmap *,void *);
static struct efi_boot_memmap M;
static bool efi_disable_pci_dma;
static unsigned Case,Get,Raw,Process,Exit,Free,Disable,Sequence;
static void efi_pci_disable_bridge_busmaster(void){assert(Sequence++==0);Disable++;}
static efi_status_t efi_get_memory_map(struct efi_boot_memmap **out,bool install){
 assert(Sequence++==(efi_disable_pci_dma?1u:0u));assert(install);Get++;
 if(Case==1)return EFI_OUT_OF_RESOURCES;
 M.map_size=128;M.buff_size=sizeof(M.map);M.map_key=11;M.desc_size=48;M.desc_ver=1;*out=&M;return EFI_SUCCESS;
}
static efi_status_t process(struct efi_boot_memmap *m,void *priv){
 assert(priv==&Case&&m==&M);Process++;
 assert(m->map_key==(Process==1?11u:22u));assert(m->map_size==(Process==1?128u:256u));
 if(Case==2&&Process==1)return EFI_DEVICE_ERROR;
 if(Case==6&&Process==2)return EFI_DEVICE_ERROR;
 return EFI_SUCCESS;
}
static efi_status_t mock_free_pool(void *p){assert(p==&M&&Exit==0);Free++;return EFI_SUCCESS;}
static efi_status_t mock_get_memory_map(unsigned long *size,void *data,unsigned long *key,unsigned long *stride,uint32_t *version){
 Raw++;assert(Exit==1&&Process==1&&Get==1&&Free==0);assert(data==M.map&&*size==sizeof(M.map));
 if(Case==5)return EFI_DEVICE_ERROR;
 if(Case==8){*size=sizeof(M.map)+48;return EFI_BUFFER_TOO_SMALL;}
 *size=256;*key=22;*stride=48;*version=1;return EFI_SUCCESS;
}
static efi_status_t mock_exit_boot_services(void *handle,unsigned long key){
 Exit++;assert(handle==&M&&Process==Exit&&Get==1&&Free==0);
 assert(key==(Exit==1?11u:22u));
 if(Exit==1){if(Case==0)return EFI_SUCCESS;if(Case==3)return EFI_DEVICE_ERROR;return EFI_INVALID_PARAMETER;}
 assert(Exit==2&&Raw==1);
 if(Case==7)return EFI_INVALID_PARAMETER;
 return EFI_SUCCESS;
}
#define efi_bs_call(method,...) mock_##method(__VA_ARGS__)
@FUNCTION@
int main(void){
 for(unsigned pci=0;pci<2;pci++)for(Case=0;Case<9;Case++){
  memset(&M,0,sizeof(M));Get=Raw=Process=Exit=Free=Disable=Sequence=0;efi_disable_pci_dma=pci;
  efi_status_t status=efi_exit_boot_services(&M,&Case,process);
  efi_status_t expected[]={EFI_SUCCESS,EFI_OUT_OF_RESOURCES,EFI_DEVICE_ERROR,EFI_DEVICE_ERROR,EFI_SUCCESS,EFI_DEVICE_ERROR,EFI_DEVICE_ERROR,EFI_INVALID_PARAMETER,EFI_BUFFER_TOO_SMALL};
  unsigned processes[]={1,0,1,1,2,1,2,2,1},exits[]={1,0,0,1,2,1,1,2,1};
  assert(status==expected[Case]&&Process==processes[Case]&&Exit==exits[Case]);
  assert(Get==1&&Raw==(Case>=4?1u:0u)&&Free==(Case==2?1u:0u)&&Disable==pci);
 }
 puts("PASS: 18 original-source Linux exit cases; refreshed map, single retry, no allocation/free after exit attempt");
}
'''


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--source', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    source = a.source.read_bytes()
    digest = hashlib.sha256(source).hexdigest()
    if digest != '45201317b83d277651c5db4c7aa7534124b35c29b3bf1243d41921d2f7ef23cd':
        raise ValueError('Unreviewed Linux source')
    text = source.decode()
    start = text.index('efi_status_t efi_exit_boot_services(')
    brace = text.index('{', start)
    # This pinned function has no braces in comments/strings. Keep the actual
    # complete body verbatim; do not model its retry algorithm in Python.
    depth = 1
    end = brace + 1
    while depth:
        if text[end] == '{':
            depth += 1
        elif text[end] == '}':
            depth -= 1
        end += 1
    function = text[start:end]
    a.output.mkdir(parents=True, exist_ok=False)
    harness = a.output / 'test.c'
    harness.write_text(HARNESS.replace('@FUNCTION@', function))
    command = ['clang', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
               '-g', str(harness), '-o', str(a.output / 'test')]
    subprocess.run(command, check=True)
    result = subprocess.check_output([str(a.output / 'test')], text=True)
    report = {'status': 'PASS', 'cases': 18, 'source_sha256': digest,
              'function_sha256': hashlib.sha256(function.encode()).hexdigest(),
              'command': command, 'result': result.strip(),
              'scope': __doc__, 'limits': 'Mock EFI services; upstream source-reference, not exact built kernel or real firmware'}
    (a.output / 'result.json').write_text(json.dumps(report, indent=2) + '\n')
    print(result, end='')


if __name__ == '__main__':
    main()

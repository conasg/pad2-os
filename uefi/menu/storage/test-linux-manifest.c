#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "Pad2LinuxManifest.h"
static void fixcrc(uint8_t *p){uint32_t c=Pad2BsCrc32(p,188);for(unsigned i=0;i<4;++i)p[188+i]=(uint8_t)(c>>(8*i));}
int main(int argc,char **argv) {
  assert(argc==2);uint8_t original[192],p[192];PAD2_LINUX_MANIFEST m;
  FILE *f=fopen(argv[1],"rb");assert(f && fread(original,1,192,f)==192 && fgetc(f)==EOF);fclose(f);
  assert(Pad2LinuxManifestParse(original,192,&m));
  for(unsigned i=0;i<192;++i){memcpy(p,original,192);p[i]^=1;assert(!Pad2LinuxManifestParse(p,192,&m));}
  for(unsigned i=0;i<192;++i)assert(!Pad2LinuxManifestParse(original,i,&m));
  for(unsigned i=0;i<4;++i){memcpy(p,original,192);memset(p+28+i*40,0,8);fixcrc(p);assert(!Pad2LinuxManifestParse(p,192,&m));
    memcpy(p,original,192);memset(p+28+i*40,255,8);fixcrc(p);assert(!Pad2LinuxManifestParse(p,192,&m));
    memcpy(p,original,192);memset(p+36+i*40,0,32);fixcrc(p);assert(!Pad2LinuxManifestParse(p,192,&m));}
  memcpy(p,original,192);p[148]|=1;fixcrc(p);assert(!Pad2LinuxManifestParse(p,192,&m));
  puts("PASS: actual payload manifest, all-byte corruption and truncation, bounded lengths, hashes and command alignment");
  return 0;
}

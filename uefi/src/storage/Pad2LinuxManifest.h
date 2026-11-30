/* Offline foundation for reference-free Linux loading. Not wired into v22.
 * Fixed filenames in EFI/PAD2/LINUX: Image.efi, pad2.dtb, initrd.gz,
 * cmdline.utf16. CRC protects manifest integrity; SHA256 binds file contents.
 * Neither authenticates an attacker-controlled ESP. No I/O or allocation here.
 */
#ifndef PAD2_LINUX_MANIFEST_H
#define PAD2_LINUX_MANIFEST_H
#include "Pad2BootStore.h"
#define PAD2_LINUX_MANIFEST_BYTES 192u
typedef struct { uint64_t Bytes[4]; const uint8_t *Sha256[4]; } PAD2_LINUX_MANIFEST;
static int Pad2LinuxManifestParse(const uint8_t *p,size_t n,PAD2_LINUX_MANIFEST *out) {
  static const uint64_t minimum[4]={64,40,1,2};
  static const uint64_t maximum[4]={134217728,2097152,134217728,8192};
  if(!p || !out || n!=PAD2_LINUX_MANIFEST_BYTES || memcmp(p,"PD2LNX01",8) ||
     Pad2Lo32(p+8)!=1 || Pad2Lo32(p+12)!=4 || Pad2Lo32(p+16)!=n ||
     !Pad2BsZero(p+20,8) || Pad2BsCrc32(p,188)!=Pad2Lo32(p+188))return 0;
  PAD2_LINUX_MANIFEST m;
  for(unsigned i=0;i<4;++i) {
    const uint8_t *record=p+28+i*40;
    m.Bytes[i]=Pad2Bs64(record);m.Sha256[i]=record+8;
    if(m.Bytes[i]<minimum[i] || m.Bytes[i]>maximum[i] || Pad2BsZero(m.Sha256[i],32))return 0;
  }
  if(m.Bytes[3]&1)return 0;
  *out=m;return 1;
}
#endif

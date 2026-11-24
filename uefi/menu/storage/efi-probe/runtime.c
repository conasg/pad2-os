/* Minimal freestanding memory functions for the isolated EFI test application. */
#include <Uefi.h>
#include <stddef.h>
void *memcpy(void *d,const void *s,size_t n) {
  unsigned char *a=d; const unsigned char *b=s;
  for (size_t i=0;i<n;++i) a[i]=b[i]; return d;
}
void *memset(void *d,int v,size_t n) {
  unsigned char *a=d; for (size_t i=0;i<n;++i) a[i]=(unsigned char)v; return d;
}
void *memmove(void *d,const void *s,size_t n) {
  unsigned char *a=d; const unsigned char *b=s;
  if ((UINTN)a<(UINTN)b) for (size_t i=0;i<n;++i) a[i]=b[i];
  else for (size_t i=n;i;--i) a[i-1]=b[i-1]; return d;
}
int memcmp(const void *a,const void *b,size_t n) {
  const unsigned char *x=a,*y=b;
  for (size_t i=0;i<n;++i) if (x[i]!=y[i]) return x[i]<y[i] ? -1 : 1;
  return 0;
}
VOID *EFIAPI CopyMem(VOID *d,CONST VOID *s,UINTN n) {return memmove(d,s,n);}
VOID *EFIAPI SetMem(VOID *d,UINTN n,UINT8 v) {return memset(d,v,n);}
INTN EFIAPI CompareMem(CONST VOID *a,CONST VOID *b,UINTN n) {return memcmp(a,b,n);}

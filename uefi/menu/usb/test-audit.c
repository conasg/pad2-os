#define EfiMain AuditMain
#include "UsbBootAudit.c"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static EFI_FILE_PROTOCOL Root,File;static unsigned Mode,Closes,Position;
static EFI_STATUS EFIAPI volume(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *s,EFI_FILE_PROTOCOL **r){(void)s;*r=&Root;return Mode==1?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI open(EFI_FILE_PROTOCOL *r,EFI_FILE_PROTOCOL **f,CHAR16 *n,UINT64 mode,UINT64 attr){assert(r==&Root&&mode==EFI_FILE_MODE_READ&&!attr&&n[0]=='\\');*f=&File;return Mode==2?EFI_NOT_FOUND:EFI_SUCCESS;}
static EFI_STATUS EFIAPI close(EFI_FILE_PROTOCOL *f){(void)f;Closes++;return Mode==8?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI pos(EFI_FILE_PROTOCOL *f,UINT64 p){assert(f==&File&&p==64);Position=1;return Mode==6?EFI_DEVICE_ERROR:EFI_SUCCESS;}
static EFI_STATUS EFIAPI read(EFI_FILE_PROTOCOL *f,UINTN *n,VOID *buf){assert(f==&File);unsigned char *d=buf;memset(d,0,*n);
 if(!Position){assert(*n==64);d[0]='M';d[1]='Z';d[60]=64;if(Mode==3)*n=10;if(Mode==4)d[0]=0;if(Mode==5)d[63]=1;}
 else {assert(*n==26);d[0]='P';d[1]='E';d[4]=0x64;d[5]=0xaa;d[24]=0x0b;d[25]=2;if(Mode==7)d[5]=0;}
 return EFI_SUCCESS;}
int main(void){EFI_SIMPLE_FILE_SYSTEM_PROTOCOL fs={0};fs.OpenVolume=volume;Root.Open=open;Root.Close=File.Close=close;File.Read=read;File.SetPosition=pos;
 for(Mode=0;Mode<9;Mode++){Closes=Position=0;EFI_STATUS s=fallback(&fs);assert((s==EFI_SUCCESS)==(Mode==0));assert(Closes==(Mode==1?0:Mode==2?1:2));}
 puts("PASS:9 fallback file cases; read-only mode, missing/truncated/wrong-architecture/bad-offset files, I/O and close failures");return 0;}

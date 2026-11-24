/* VM-only wrapper around the unchanged production writer. Pause only after
 * successful fsync calls. Never compiled into the installed menu or OS tool.
 * Console markers bypass the parent's captured stdout so the host can observe
 * a real barrier, kill the VM, and inspect the unmodified disk read-only.
 */
#define fsync vm_fsync
#include "boot-store-tool.c"
#undef fsync
#include <sys/syscall.h>
int vm_fsync(int fd) {
  int status=(int)syscall(SYS_fsync,fd);
  static unsigned calls;
  if(status)return status;
  ++calls;
  const char *request=getenv("PAD2_VM_CUT_FLUSH");
  unsigned step=request?(unsigned)atoi(request):0;
  if(step>=1&&step<=3&&calls==2*step){
    int console=open("/dev/console",O_WRONLY|O_CLOEXEC);
    if(console<0)_exit(97);
    if(dprintf(console,"PAD2 VFAT CUT READY registry-flush-%u\n",step)<0)_exit(98);
    close(console);
    for(;;)pause();
  }
  return status;
}

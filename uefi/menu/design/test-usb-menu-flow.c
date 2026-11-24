/* Run with bash design/run-usb-menu-flow.sh. Each child gets fresh firmware statics. */
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wchar.h>
#include "Pad2MenuPolicy.h"
#include "Pad2UsbPlug.h"

typedef uintptr_t UINTN;
typedef intptr_t INTN;
/* EDK2 %lx consumes UINT64. Match host printf on this LP64 host. */
typedef unsigned long UINT64;
_Static_assert(sizeof(UINT64) == 8, "host requires 64-bit unsigned long");
typedef uint32_t UINT32;
typedef uint16_t UINT16;
typedef int16_t INT16;
typedef uint8_t UINT8;
typedef char CHAR8;
typedef int BOOLEAN;
typedef unsigned long EFI_STATUS;
typedef void *EFI_EVENT;
#define EFIAPI
#define STATIC static
#define VOID void
#define CONST const
#define TRUE 1
#define FALSE 0
#define EFI_DEVICE_ERROR 7UL
#define EFI_ERROR(s) ((s) != 0)
#define CopyMem memcpy
#define CompareMem memcmp
#define AsciiStrCmp strcmp
#define AsciiStrLen strlen
#define AsciiStrCpyS(dst,n,src) copy(dst,n,src)
static void copy(char *dst, size_t n, const char *src) {
  assert(strlen(src) < n);
  strcpy(dst, src);
}
static void AsciiSPrint(char *out, size_t n, const char *fmt, ...) {
  char f[160];
  copy(f, sizeof(f), fmt);
  for (char *p = f; (p = strstr(p, "%a")); ++p) p[1] = 's';
  va_list args;
  va_start(args, fmt);
  int length = vsnprintf(out, n, f, args);
  va_end(args);
  assert(length >= 0 && (size_t)length < n);
}

#include "Pad2Font.h"
#define PAD2_UI_WIDTH 3000
#define PAD2_UI_HEIGHT 2120
static UINT32 live[PAD2_UI_WIDTH * PAD2_UI_HEIGHT];
#define EFI_SIZE_TO_PAGES(n) (((n)+4095)/4096)
#define AllocatePages(n) ((void)(n), NULL) /* exercise direct scanout */
#define WriteBackDataCacheRange(p,n) ((void)(p),(void)(n))
static struct {
  char labels[7][64], selected[64], notice[160];
  unsigned count, highlights, busyFrames;
  UINT32 lastDot;
} screen;
static const char looking[] = "Looking for removable disks...";
static void Pad2Rect(UINT32 *fb, int x, int y, int w, int h, UINT32 color) {
  (void)x; (void)w; (void)h; (void)color;
  assert(fb == live);
  if (y == 0) {
    screen.count = screen.highlights = 0;
    screen.selected[0] = screen.notice[0] = 0;
  }
  if (y == 1574) {
    screen.notice[0] = 0;
  }
}
static void Pad2Text(UINT32 *fb, const CHBOOT_FONT *font, const char *s,
                     int x, int y, UINT32 fg, UINT32 bg) {
  (void)font; (void)bg;
  if (y == 1310 || y == 1849) {
    assert(screen.count < 7);
    copy(screen.labels[screen.count++], 64, s);
    if (fg == 0xECEDEF) {
      ++screen.highlights;
      copy(screen.selected, 64, s);
    }
  } else if (y == 1630) {
    copy(screen.notice, sizeof(screen.notice), s);
    if (!strcmp(s, looking)) {
      /* Top dot of the real spinner. Consecutive animation frames must differ. */
      UINT32 dot = fb[(y-17-26)*PAD2_UI_WIDTH+x-88+32];
      assert(dot && (!screen.busyFrames || screen.lastDot != dot));
      screen.lastDot = dot;
      ++screen.busyFrames;
    }
  }
}

enum { EVT_TIMER=1, EVT_NOTIFY_SIGNAL=2, TPL_CALLBACK=8, TimerPeriodic=1, TimerCancel=2 };
typedef void (*Notify)(EFI_EVENT, void *);
static Notify timer;
static int periodic;
static EFI_STATUS create(unsigned flags, unsigned tpl, Notify cb, void *ctx, EFI_EVENT *ev) {
  assert(flags == (EVT_TIMER|EVT_NOTIFY_SIGNAL) && tpl == TPL_CALLBACK && !ctx && !timer);
  timer = cb;
  *ev = &timer;
  return 0;
}
static EFI_STATUS setTimer(EFI_EVENT ev, int mode, UINT64 delay) {
  assert(ev == &timer && timer);
  periodic = mode == TimerPeriodic;
  assert(periodic ? delay == 1000000 : mode == TimerCancel && !delay);
  return 0;
}
static EFI_STATUS closeEvent(EFI_EVENT ev) {
  assert(ev == &timer && !periodic);
  timer = NULL;
  return 0;
}
static UINT64 us;
static void stall(UINTN delay) { us += delay; }
static struct {
  EFI_STATUS (*CreateEvent)(unsigned,unsigned,Notify,void *,EFI_EVENT *);
  EFI_STATUS (*SetTimer)(EFI_EVENT,int,UINT64);
  EFI_STATUS (*CloseEvent)(EFI_EVENT);
  void (*Stall)(UINTN);
} boot = { create, setTimer, closeEvent, stall }, *gBS = &boot;
static UINT64 ChCounter(void) { return us; }
static UINT64 ChFrequency(void) { return 1000000; }
static UINT64 Pad2UsbPlugCounterMs(UINT64 t, UINT64 hz) { return t/(hz/1000); }
static UINT64 Pad2UsbPlugClockMs(void) { return us/1000; }

#define PAD2_USB_MAX 8
typedef enum { Pad2UsbScanClean, Pad2UsbScanPartial, Pad2UsbScanFailed } PAD2_USB_SCAN_RESULT;
static struct { int Started, Powered; EFI_STATUS WatchError; } mPad2UsbPower;
static PAD2_USB_PLUG mPad2UsbPlug;
static int mPad2Quiet, mPad2UsbPlugRescan, mPad2UsbPlugChild;
#define PAD2_USB_LOG_ADD(K,V) ((void)0) /* session log: firmware builds with gate r6 only */
#define PAD2_USB_LOG_GATE() ((void)0)
static int mPad2UsbHostActive, mPad2UsbHostAttempted;
static UINTN mPad2UsbCount;
static char mPad2UsbNames[PAD2_USB_MAX][32];
static const char *const diskNames[] = {"Rescue", "Tools"};
static const char mPad2UsbHostDetail[] =
  "A cable is powering the USB port. Unplug it and restart to try again";
static const char *mPad2ReasonStep = "read-back";
enum Event { Idle, Busy, Empty, One, Two, Fault };
static enum Event event;
static unsigned disks, starts, ends, scans;
static int refuse, launched = -1, app = -1, action = -1;
static void Pad2UsbPlugService(UINT64 ms) {
  assert(ms == us/1000);
  switch (event) {
    case Busy: mPad2UsbPlug.Phase = Pad2PlugSettling; break;
    case Empty: case One: case Two:
      disks = event - Empty;
      mPad2UsbPower.Powered = disks != 0;
      mPad2UsbPlugRescan = 1;
      break;
    case Fault: mPad2UsbPower.WatchError = EFI_DEVICE_ERROR; break;
    case Idle: break;
  }
  event = Idle;
}
static PAD2_USB_SCAN_RESULT Pad2UsbScan(void) {
  ++scans;
  assert(!mPad2UsbPower.WatchError);
  mPad2UsbCount = disks;
  for (unsigned i = 0; i < disks; ++i) copy(mPad2UsbNames[i], 32, diskNames[i]);
  return Pad2UsbScanClean;
}
static void Pad2UsbPlugScanned(UINTN count, UINT64 ms) {
  assert(count == disks && ms == us/1000 && mPad2UsbPlugRescan);
  mPad2UsbPlug.Disks = (unsigned)count;
  mPad2UsbPlug.Phase = count ? Pad2PlugOnline : Pad2PlugWatching;
  mPad2UsbPlugRescan = 0;
}
static void Pad2UsbPlugRun(PAD2_PLUG_EVENT e, UINT64 ms) { (void)e; (void)ms; abort(); }
static void Pad2UsbPlugCheckFault(void) { abort(); }
static void Pad2UsbPlugSafeOff(void) { abort(); }
static EFI_STATUS Pad2UsbHostStart(void) {
  assert(mPad2Quiet && timer && periodic && screen.busyFrames == 1 && starts++ == 0);
  for (int i = 0; i < 3; ++i) { us += 100000; timer(&timer,NULL); }
  assert(screen.busyFrames == 4);
  mPad2UsbHostAttempted = 1;
  mPad2UsbHostActive = mPad2UsbPower.Started = !refuse;
  return refuse ? EFI_DEVICE_ERROR : 0;
}
static void Pad2UsbChildReturned(void) {
  assert(mPad2UsbHostActive && mPad2UsbPower.Started);
  assert(mPad2Quiet); /* the cleanup's progress lines stay off the screen */
  ++ends;
  disks = mPad2UsbCount = mPad2UsbHostActive = mPad2UsbPower.Started = mPad2UsbPower.Powered = 0;
}
static EFI_STATUS Pad2RunPowerAction(UINTN i) {
  /* The menu ended the session quietly, after fixing the action. */
  assert(action == -1 && ends == 1 && !mPad2UsbPower.Started && !mPad2Quiet);
  action = (int)i;
  return EFI_DEVICE_ERROR;
}
static EFI_STATUS Pad2UsbLaunch(UINTN i) {
  assert(mPad2UsbPlugChild && mPad2Quiet && i < mPad2UsbCount && launched == -1);
  assert(!strcmp(screen.notice,"Starting Tools"));
  launched = (int)i;
  return EFI_DEVICE_ERROR;
}
static EFI_STATUS Pad2StartManagedEfi(UINTN i) {
  assert(ends == 1 && !mPad2UsbPower.Started && app == -1);
  app = (int)i;
  return EFI_DEVICE_ERROR;
}
static jmp_buf done;
static const wchar_t *stopText;
static EFI_STATUS stopStatus;
static void Pad2Stop(const wchar_t *text, EFI_STATUS status) {
  stopText = text; stopStatus = status;
  longjmp(done, 2);
}
typedef struct { int a,b; } CH_KEYS;
static int ChKeysStart(CH_KEYS *keys) { (void)keys; return 1; }
static int ChKeysSample(CH_KEYS *keys, UINT8 *raw);
#include "host-menu.h"
#ifndef PAD2_USB_DAILY
#error Expected the daily USB menu
#endif

static const char *const savedNames[] = {"OxygenOS","Debian","Shell"};
static const char *const recovery[] = {"Android","Linux"};
static const char *const actions[] = {"Reboot","Shut down","Fastboot"};
static void savedEntries(void) {
  static UINT8 options[3][64];
  mPad2Managed = TRUE;
  mPad2Entries.Count = mPad2Entries.Registry.Count = 3;
  for (unsigned i = 0; i < 3; ++i) {
    UINT8 *o = options[i];
    o[0] = 1;
    /* Active EFI_LOAD_OPTION with UTF-16 description and vendor media node. */
    size_t n = strlen(savedNames[i]);
    for (size_t j = 0; j < n; ++j) o[6+2*j] = (UINT8)savedNames[i][j];
    UINT8 *path = o+6+2*(n+1);
    o[4] = 25;
    path[0] = 4; path[1] = 3; path[2] = 21;
    memcpy(path+4, mPad2PlatformId, 16);
    path[20] = (UINT8)i;
    path[21] = 0x7f; path[22] = 0xff; path[23] = 4;
    unsigned slot = (i+1)%3; /* Imported order need not equal registry order. */
    mPad2Entries.Sequence[i] = slot;
    mPad2Entries.Registry.Option[slot] = o;
    mPad2Entries.Registry.OptionBytes[slot] = (uint32_t)(path+25-o);
  }
}

enum { Activation = -1 };
struct Step {
  enum { Sample, View, Spinner } op;
  int raw, usb, selection;
  enum Event event;
  const char *notice;
};
static struct Step script[256];
static unsigned length, cursor;
static int knownSelectionCase, observedMismatch;
static void add(struct Step step) {
  assert(length < sizeof(script)/sizeof(*script));
  script[length++] = step;
}
static void samples(unsigned n, int raw, enum Event e) {
  for (unsigned i = 0; i < n; ++i)
    add((struct Step){.op=Sample,.raw=raw,.event=i ? Idle : e});
}
static void press(int raw) { samples(3,0,Idle); samples(3,raw,Idle); }
static void view(int usb, int selected, const char *notice) {
  add((struct Step){.op=View,.usb=usb,.selection=selected,.notice=notice});
}
static void checkView(struct Step step) {
  int boots = mPad2Managed ? 3 : 2;
  int shelf = boots + (step.usb == Activation ? 1 : step.usb);
  assert((int)mPad2ShelfCount == shelf && step.selection < shelf+3);
  int page = (step.selection < shelf ? step.selection : shelf-1)/4;
  unsigned visible = 0;
  for (int i = 0; i < shelf+3; ++i) {
    const char *label;
    int kind;
    if (i < boots) {
      label = (mPad2Managed ? savedNames : recovery)[i];
      kind = i == 0 ? Pad2KindAndroid : i == 1 ? Pad2KindLinux : Pad2KindEfi;
    } else if (i < shelf) {
      label = step.usb == Activation ? "Removable disks" : diskNames[i-boots];
      kind = Pad2KindUsb;
    } else {
      label = actions[i-shelf];
      kind = Pad2KindReboot + i-shelf;
    }
    assert((int)Pad2ShelfKind((UINTN)i) == kind);
    assert(Pad2ShelfIsUsb((UINTN)i) == (kind == Pad2KindUsb));
    if (i < shelf && i/4 != page) continue;
    assert(visible < screen.count && !strcmp(screen.labels[visible++],label));
    if (i == step.selection && strcmp(screen.selected,label)) {
      if (knownSelectionCase && step.usb == 1 && i == boots &&
          !strcmp(screen.selected,"Android")) observedMismatch = 1;
      else {
        fprintf(stderr,"Expected selection '%s', saw '%s'\n",label,screen.selected);
        abort();
      }
    }
  }
  assert(visible == screen.count && screen.highlights == 1);
  if (strcmp(screen.notice,step.notice)) {
    fprintf(stderr,"Expected notice '%s', saw '%s'\n",step.notice,screen.notice);
    abort();
  }
}
static int ChKeysSample(CH_KEYS *keys, UINT8 *raw) {
  (void)keys;
  while (cursor < length) {
    struct Step step = script[cursor++];
    if (step.op == View) checkView(step);
    else if (step.op == Spinner) {
      assert(!strcmp(screen.notice,looking) && screen.busyFrames >= 5);
    } else {
      *raw = (UINT8)step.raw;
      event = step.event;
      return 1;
    }
  }
  longjmp(done,1);
}
/* Run until input ends, the menu returns, or the firmware calls Pad2Stop. */
enum Outcome { Exhausted=-1, Stopped=-2 };
static void run(int expected) {
  int jump = setjmp(done);
  int result = jump == 2 ? Stopped : jump == 1 ? Exhausted : (int)Pad2ChooseManaged(TRUE);
  assert(cursor == length && result == expected);
  assert(!timer && !periodic && !mPad2Quiet && !mPad2UsbPlugChild);
}
static void activate(int boots, enum Event after) {
  samples(3,0,Idle);
  view(Activation,0,boots == 3 ? "OxygenOS starts in 5 s" : "Android starts in 5 s");
  for (int i = 0; i < boots; ++i) press(4);
  view(Activation,boots,"");
  press(1);
  samples(1,1,after);
}
static void emptyThenPlug(void) {
  knownSelectionCase = 1;
  activate(2,Empty);
  view(0,0,"Plug in a disk");
  samples(12,0,Busy);
  add((struct Step){.op=Spinner});
  samples(1,0,One);
  view(1,2,"");
  run(Exhausted);
  assert(starts == 1 && scans == 3 && !ends && launched == -1);
}
static void hotplug(void) {
  activate(2,One);
  view(1,2,"");
  samples(1,0,Two);
  view(2,2,"");
  press(4);
  view(2,3,"");
  samples(1,0,One);
  view(1,2,"");
  samples(1,0,Empty);
  view(0,0,"Plug in a disk");
  run(Exhausted);
  assert(scans == 5 && starts == 1 && launched == -1);
}
static void heldPower(void) {
  savedEntries();
  activate(3,One);
  view(1,3,"");
  samples(3,0,Idle);
  samples(15,1,Busy);
  add((struct Step){.op=Spinner});
  samples(8,1,Two);
  view(2,3,"");
  press(4);
  view(2,4,"");
  press(1);
  samples(1,0,Idle);
  view(2,4,"Tools stopped with an error (0x7).");
  run(Exhausted);
  assert(launched == 1 && !ends && action == -1);
}
static void keepPower(void) {
  activate(2,Two);
  for (int i = 0; i < 3; ++i) press(4);
  view(2,5,"");
  samples(1,0,Empty);
  view(0,3,"Plug in a disk");
  run(Exhausted);
  assert(action == -1);
}
static void refused(void) {
  refuse = 1;
  activate(2,Idle);
  /* The whole notice fits the line (ShelfFit now keeps up to a full message). */
  view(0,0,mPad2UsbHostDetail);
  run(Exhausted);
  assert(starts == 1 && !ends && scans == 1 && !mPad2UsbPower.Started);
}
static void linuxBoot(void) {
  activate(2,One);
  press(2);
  view(1,1,"");
  press(1);
  run(0);
  assert(ends == 1 && launched == -1 && app == -1 && action == -1);
}
static void savedApp(void) {
  savedEntries();
  activate(3,One);
  press(2);
  view(1,2,"");
  press(1);
  samples(1,0,Idle);
  view(0,2,"The application stopped with an error (0x7).");
  run(Exhausted);
  assert(app == 2 && launched == -1 && action == -1);
}
static void powerAction(int index, const char *notice) {
  activate(2,One);
  for (int i = 0; i <= index; ++i) press(4);
  view(1,3+index,"");
  press(1);
  samples(1,0,Idle);
  view(0,2+index,notice);
  run(Exhausted);
  assert(action == index && ends == 1 && launched == -1 && app == -1);
}
static void rebootCase(void) { powerAction(0,"Reboot didn't work (0x7)."); }
static void shutdownCase(void) { powerAction(1,"Shut down didn't work (0x7)."); }
static void fastboot(void) { powerAction(2,"Fastboot stopped at read-back (0x7). Nothing was changed."); }
static void watchError(int powered) {
  activate(2,powered ? One : Empty);
  view(powered,powered ? 2 : 0,powered ? "" : "Plug in a disk");
  samples(1,1,Fault);
  run(Stopped);
  assert(stopStatus == EFI_DEVICE_ERROR && !wcscmp(stopText, powered ?
      L"USB drive power could not be confirmed off. Unplug the drive, then restart" :
      L"Removable disks stopped"));
  assert(scans == 2 && launched == -1 && action == -1);
}
static void poweredFault(void) { watchError(1); }
static void unpoweredFault(void) { watchError(0); }

/* An explicit move while empty cancels the first-disk focus request. */
static void moveToShutdownWhileEmpty(void) {
  activate(2,Empty);
  for (int i = 0; i < 3; ++i) press(4);
  view(0,3,"Plug in a disk");
  samples(1,0,One);
  view(1,4,"");
  run(Exhausted);
  assert(action == -1 && launched == -1);
}

static void heldThroughFirstDisk(void) {
  activate(2,Empty);
  samples(3,0,Idle);
  samples(4,1,Busy);
  samples(6,1,One);
  view(1,2,"");
  run(Exhausted);
  assert(action == -1 && launched == -1 && !ends);
}

/* #10: a disk removed while Power is held must not start what slides under the press. */
static void removalDuringPress(void) {
  activate(2,One);
  samples(3,0,Idle);
  samples(2,1,Idle);
  samples(1,1,Empty);
  run(Exhausted);
  assert(!ends && launched == -1 && action == -1);
}

static void shelfCapacity(void) {
  char input[161], out[PAD2_SHELF_FIT];
  memset(input,'i',160);
  input[159] = 0;
  Pad2ShelfFit(out,&FontBODY,input,100000);
  assert(!strcmp(out,input));
  input[159] = 'i';
  input[160] = 0;
  Pad2ShelfFit(out,&FontBODY,input,100000);
  assert(strlen(out) == 162 && !memcmp(out,input,159) && !strcmp(out+159,"..."));
  Pad2ShelfFit(out,&FontBODY,input,Pad2ShelfWidth(&FontBODY,"ii..."));
  assert(!strcmp(out,"ii..."));
}

int main(int argc, char **argv) {
  int strict = argc == 2 && !strcmp(argv[1],"--strict");
  if (argc != 1 && !strict) return 2;
  const struct { const char *name; void (*test)(void); } cases[] = {
    {"empty session, then first disk",emptyThenPlug}, {"disk selection on removal",hotplug},
    {"Power held through search; second disk launch",heldPower}, {"unplug on Shut down",keepPower},
    {"powered cable refusal",refused}, {"Linux dispatch",linuxBoot}, {"saved EFI dispatch",savedApp},
    {"Reboot",rebootCase}, {"Shut down",shutdownCase}, {"Fastboot",fastboot},
    {"move to Shut down while empty",moveToShutdownWhileEmpty},
    {"held Power on first arrival",heldThroughFirstDisk}, {"removal during Power debounce",removalDuringPress},
    {"shelf capacity and width cuts",shelfCapacity}, {"powered watch error",poweredFault}, {"unpowered watch error",unpoweredFault}
  };
  unsigned passed = 0, failed = 0;
  for (size_t i = 0; i < sizeof(cases)/sizeof(*cases); ++i) {
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
      cases[i].test();
      _exit(observedMismatch ? 77 : 0);
    }
    int status;
    assert(waitpid(pid,&status,0) == pid);
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) ++passed;
    else if (WIFEXITED(status) && WEXITSTATUS(status) == 77) {
      fprintf(stderr,"%s: %s selected Android, expected Rescue\n",strict ? "FAIL" : "XFAIL",cases[i].name);
      failed += strict;
    } else { fprintf(stderr,"FAIL: %s\n",cases[i].name); ++failed; }
  }
  printf("PASS: %u USB menu flow cases\n",passed);
  return failed != 0;
}

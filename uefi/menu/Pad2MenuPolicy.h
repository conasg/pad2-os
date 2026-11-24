#ifndef PAD2_MENU_POLICY_H
#define PAD2_MENU_POLICY_H
/* Standalone input policy: PAD2_STORE_MAX_OPTIONS saved entries, PAD2_USB_MAX
 * disks (or one activation tile), and PAD2_POWER_ACTION_COUNT power actions. */
#define PAD2_MENU_MAX_ENTRIES (32u + 8u + 3u)
/* Return -2 on input error, -1 while waiting, or selected entry on a fresh press. */
typedef struct { unsigned Selected, Last, Count, Stable, Armed; } PAD2_MENU_STATE;
static int Pad2MenuTickCount(PAD2_MENU_STATE *S, unsigned Raw, int Valid,unsigned Entries) {
  if (!Valid || !Entries || Entries>PAD2_MENU_MAX_ENTRIES || S->Selected>=Entries) { S->Armed=0; return -2; }
  if (Raw!=S->Last) { S->Last=Raw; S->Count=1; return -1; }
  if (S->Count<3) ++S->Count;
  if (S->Count<3 || S->Stable==Raw) return -1;
  S->Stable=Raw;
  if (!Raw) { S->Armed=1; return -1; }
  if (!S->Armed) return -1;
  S->Armed=0;
  if (Raw==1) return (int)S->Selected;
  /* Volume up (2) moves back, volume down (4) forward; stop at the ends (no wrap,
     so Volume up from the first entry can't land on Fastboot or Shut down). */
  if (Raw==2 && S->Selected>0) --S->Selected;
  if (Raw==4 && S->Selected+1<Entries) ++S->Selected;
  return -1;
}
static inline int Pad2MenuTick(PAD2_MENU_STATE *S, unsigned Raw, int Valid) {
  return Pad2MenuTickCount(S,Raw,Valid,2);
}
/* Any physical key cancels automatic boot, even before debounce completes. */
static int Pad2CountdownTickSeconds(unsigned *Active, unsigned Raw,
                            unsigned long long Elapsed, unsigned long long Frequency,unsigned Timeout) {
  if (Raw || Timeout>60 || Frequency < 1000000 || Frequency > 2000000000ULL) *Active=0;
  if (!*Active) return -1;
  if (Elapsed >= Frequency*Timeout) return 0;
  return (int)((Frequency*Timeout-Elapsed+Frequency-1)/Frequency);
}
static inline int Pad2CountdownTick(unsigned *Active, unsigned Raw,
                            unsigned long long Elapsed, unsigned long long Frequency) {
  return Pad2CountdownTickSeconds(Active,Raw,Elapsed,Frequency,5);
}
#endif

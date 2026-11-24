/* Deferred USB startup: controller effects never precede internal storage.
 * On native start failure, do not resume an OS: hardware may be partly active.
 * A caller must supply only its hash-pinned, guarded native adapters. */
typedef struct {
 void *Context;
 int (*InternalReady)(void *);
 int (*Prerequisites)(void *);
 int (*StartConfig)(void *);
 int (*PublishInit)(void *);
 int (*PublishPci)(void *);
 int (*ConnectHost)(void *);
 int (*ConnectStorage)(void *);
 int (*Scan)(void *);
} PAD2_USB_SEQUENCE;
static int Pad2UsbRun(PAD2_USB_SEQUENCE *o,unsigned *stage,int *terminal) {
 int r;*stage=1;*terminal=0;
 if(!o->InternalReady(o->Context))return -1;
 *stage=2;r=o->Prerequisites(o->Context);if(r)return r;
 *terminal=1;
 int (*steps[])(void *)={o->StartConfig,o->PublishInit,o->PublishPci,o->ConnectHost,o->ConnectStorage,o->Scan};
 for(unsigned i=0;i<6;i++){*stage=i+3;r=steps[i](o->Context);if(r)return r;}
 *stage=9;*terminal=0;return 0;
}

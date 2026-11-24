#include <assert.h>
#include <stdio.h>
#include "Pad2UsbSequence.h"
static unsigned Calls,Fail;
static int ready(void*c){(void)c;assert(Calls++==0);return Fail!=1;}
static int next(void*c){(void)c;unsigned n=++Calls;return n==Fail?-7:0;}
int main(void){PAD2_USB_SEQUENCE s={0,ready,next,next,next,next,next,next,next};
 for(Fail=0;Fail<=8;Fail++){Calls=0;unsigned stage;int terminal;int r=Pad2UsbRun(&s,&stage,&terminal);
 if(!Fail){assert(!r&&Calls==8&&stage==9&&!terminal);}else{assert(r&&Calls==Fail);assert(terminal==(Fail>=3));}}
 puts("PASS:9 deferred-start ordering cases; no native calls before internal storage/prerequisites; partial startup terminal");return 0;}

#include <assert.h>
#include <stdio.h>
#include "Pad2UsbPath.h"
int main(void){unsigned char p[]={3,5,6,0,0,0,0x7f,0xff,4,0};assert(Pad2UsbPath(p,10)==1);for(unsigned i=0;i<10;i++)assert(Pad2UsbPath(p,i)==-1);p[0]=4;assert(Pad2UsbPath(p,10)==0);p[0]=3;p[2]=0;assert(Pad2UsbPath(p,10)==-1);p[2]=255;assert(Pad2UsbPath(p,10)==-1);p[2]=6;p[1]=15;assert(Pad2UsbPath(p,10)==-1);assert(Pad2UsbPath(NULL,10)==-1);puts("PASS: USB path classification and malformed/truncated path rejection");return 0;}

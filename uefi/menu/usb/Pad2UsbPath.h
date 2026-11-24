/* Bounded UEFI device path classifier. Never read beyond supplied bytes. */
static int Pad2UsbPath(const unsigned char *p,unsigned n) {
 unsigned at=0;int usb=0;
 if(!p||n>4096)return -1;
 while(at<n){if(n-at<4)return -1;
  unsigned len=p[at+2]|((unsigned)p[at+3]<<8);
  if(len<4||len>n-at)return -1;
  if(p[at]==0x7f){if(len!=4)return -1;if(p[at+1]==0xff)return at+4==n?usb:-1;if(p[at+1]!=1)return -1;}
  if(p[at]==3&&(p[at+1]==5||p[at+1]==15||p[at+1]==16)){
   unsigned min=p[at+1]==5?6:p[at+1]==15?11:10;
   if(len<min)return -1;usb=1;
  }
  at+=len;
 }
 return -1;
}

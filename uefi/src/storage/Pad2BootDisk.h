/* Limit standard filesystem discovery to the identified main data disk.
 * UFS still initializes its LUNs, but firmware LUN BlockIo interfaces are removed
 * before any standard storage consumer starts. No read/write/repair to those LUNs.
 * Exact disk GUID is checked by the strict mirrored-GPT validator afterward.
 */
STATIC CONST UINT8 mPad2BootDiskGuid[16]={0xdd,0xa3,0x13,0xb4,0xf4,0xb7,0x94,0x9c,0x14,0xb9,0xfc,0x97,0x1c,0x01,0xeb,0x66};
STATIC VOID Pad2SelectBootDisk(EFI_HANDLE *Handles,UINTN *Count) {
  EFI_GUID Guid=EFI_BLOCK_IO_PROTOCOL_GUID;
  EFI_HANDLE Selected=NULL,*Check=NULL;UINTN Found=0,CheckCount=0;
  EFI_STATUS Status;
  if(!Handles || !Count || !*Count || *Count>8)Pad2Stop(L"Boot disk inventory",EFI_COMPROMISED_DATA);
  for(UINTN I=0;I<*Count;++I) {
    EFI_BLOCK_IO_PROTOCOL *Io=NULL;
    Status=gBS->HandleProtocol(Handles[I],&Guid,(VOID **)&Io);
    if(EFI_ERROR(Status) || !Io || !Io->Media)Pad2Stop(L"Boot disk media",EFI_DEVICE_ERROR);
    if(Io->Media->BlockSize==4096 && Io->Media->LastBlock==61305855ULL) {
      Selected=Handles[I];++Found;
    }
  }
  if(Found!=1)Pad2Stop(L"Unique main data disk",EFI_COMPROMISED_DATA);
  for(UINTN I=0;I<*Count;++I) {
    if(Handles[I]==Selected)continue;
    EFI_BLOCK_IO_PROTOCOL *Io=NULL;
    Status=gBS->HandleProtocol(Handles[I],&Guid,(VOID **)&Io);
    if(EFI_ERROR(Status))Pad2Stop(L"Firmware LUN interface",Status);
    Status=gBS->UninstallProtocolInterface(Handles[I],&Guid,Io);
    if(EFI_ERROR(Status))Pad2Stop(L"Isolate firmware LUN",Status);
  }
  Status=gBS->LocateHandleBuffer(ByProtocol,&Guid,NULL,&CheckCount,&Check);
  if(EFI_ERROR(Status) || CheckCount!=1 || !Check || Check[0]!=Selected)
    Pad2Stop(L"Verify boot disk isolation",EFI_COMPROMISED_DATA);
  FreePool(Check);Handles[0]=Selected;*Count=1;
  Pad2Message(L"Filesystem discovery restricted to the main data disk.\r\n");
}

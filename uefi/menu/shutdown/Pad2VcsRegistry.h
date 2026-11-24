/* Bounded inspection only; do not call DAL Attach to test for an existing device. */
STATIC BOOLEAN Pad2VcsRegistryClear(CONST UINT64 *Modules,CONST UINT64 *Properties) {
 BOOLEAN ModuleRoom=FALSE,PropertyRoom=FALSE;
 for(UINTN I=0;I<32;++I){
  if(!Properties[I])PropertyRoom=TRUE;
  if(!Modules[I]){ModuleRoom=TRUE;continue;}
  CONST UINT8 *List=(CONST UINT8 *)(UINTN)Modules[I];UINT32 Count;UINT64 Entries;
  CopyMem(&Count,List,4);CopyMem(&Entries,List+8,8);
  if(Count>256 || (Count&&!Entries))return FALSE;
  for(UINTN J=0;J<Count;++J){UINT64 Entry;CopyMem(&Entry,(VOID *)(UINTN)(Entries+8*J),8);
   if(!Entry)return FALSE;
   UINT32 IdCount;UINT64 Ids;CopyMem(&IdCount,(VOID *)(UINTN)(Entry+8),4);CopyMem(&Ids,(VOID *)(UINTN)(Entry+16),8);
   if(IdCount>256 || (IdCount&&!Ids))return FALSE;
   for(UINTN K=0;K<IdCount;++K){UINT32 Id;CopyMem(&Id,(VOID *)(UINTN)(Ids+4*K),4);
    if(Id==0x02000163)return FALSE;
   }
  }
 }
 return ModuleRoom&&PropertyRoom;
}

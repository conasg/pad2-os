/* Only the qualified narrow transition may precede these load operations.
 * No legacy SetOs call, retries, notification, reset, or OS return. */
STATIC EFI_STATUS Pad2FwRunCombined(PAD2_OS_BYTE_OPS *Byte,PAD2_FW_LOAD_OPS *Load,UINTN *Step) {
 EFI_STATUS S=Pad2OsByteTransition(Byte,Step);if(S!=EFI_SUCCESS)return S;
 *Step=8;Load->Progress(Load->Context,4);
 S=Load->Load(Load->Context,0);if(S!=EFI_SUCCESS)return S;
 *Step=9;Load->Progress(Load->Context,5);
 S=Load->Load(Load->Context,1);if(S!=EFI_SUCCESS)return S;
 *Step=10;Load->Progress(Load->Context,6);
 S=Load->Connect(Load->Context);if(S!=EFI_SUCCESS)return S;
 *Step=11;return EFI_SUCCESS;
}

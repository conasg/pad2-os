/* The pinned notification driver checks matching ACK and TX completion.
 * Called only after the combined startup/connection sequence succeeds. */
STATIC EFI_STATUS Pad2FwAcknowledgedPowerOff(UINT64 *Pmic) {
 if(!Pmic||Pmic[0]!=0x10009||!Pmic[19])return EFI_UNSUPPORTED;
 Pad2Message(L"Waiting for charging firmware to acknowledge shutdown...\r\n");
 EFI_STATUS S=((EFI_STATUS(EFIAPI *)(VOID))(UINTN)Pmic[19])();
 if(S!=EFI_SUCCESS)return S;
 Pad2Message(L"Shutdown acknowledged. Powering off.\r\n");
 gBS->Stall(1000000);
 gRT->ResetSystem(EfiResetShutdown,EFI_SUCCESS,0,NULL);
 return EFI_DEVICE_ERROR; /* A returned power-off is a terminal failure. */
}

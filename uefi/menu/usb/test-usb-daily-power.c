/* Host test for the stock-UFS daily menu with USB firmware enabled. */
#include <Uefi.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static EFI_BOOT_SERVICES Boot;
static EFI_BOOT_SERVICES *gBS = &Boot;
static EFI_RUNTIME_SERVICES Runtime;
static EFI_RUNTIME_SERVICES *gRT = &Runtime;

static VOID Pad2Stop(CHAR16 *message, EFI_STATUS status)
{
    (void)message;
    (void)status;
    abort();
}

#include "Pad2UsbHandoff.h"

static EFI_STATUS EFIAPI coreExit(EFI_HANDLE image, UINTN key)
{
    (void)image;
    (void)key;
    abort();
}

static EFI_STATUS EFIAPI tableCrc(VOID *data, UINTN size, UINT32 *crc)
{
    assert(data == &Boot && size == sizeof(Boot));
    *crc = 1;
    return EFI_SUCCESS;
}

static char Events[8];
static unsigned EventCount;
static EFI_STATUS ReasonStatus;
static EFI_RESET_TYPE ExpectedReset;

static void record(char event)
{
    assert(EventCount + 1 < sizeof(Events));
    Events[EventCount++] = event;
    Events[EventCount] = '\0';
}

static EFI_STATUS EFIAPI cleanup(VOID *context)
{
    assert(context == Events);
    record('C');
    return EFI_SUCCESS;
}

/* Observe even an unarmed handoff, while exercising the real implementation. */
static VOID childReturned(VOID)
{
    record('H');
    Pad2UsbChildReturned();
}

static VOID EFIAPI reset(EFI_RESET_TYPE type, EFI_STATUS status, UINTN size, VOID *data)
{
    assert(type == ExpectedReset && status == EFI_SUCCESS && size == 0 && data == NULL);
    assert(Boot.ExitBootServices == coreExit);
    record('R');
}

#define PAD2_REBOOT_REASON_H 1
static EFI_STATUS Pad2SetRebootReasonBootloader(VOID)
{
    record('B');
    return ReasonStatus;
}

#define PAD2_STOCK_UFS 1
#define PAD2_USB_FIRMWARE 1
#define PAD2_USB_PMIC_SHUTDOWN_DIAGNOSTICS_RVA 55452
#pragma GCC poison Pad2UsbShutdownPrepare
#define Pad2UsbChildReturned childReturned
#include "../storage/Pad2PowerActions.h"
#undef Pad2UsbChildReturned

int main(void)
{
    /* B = bootloader reason, H = child returned, C = cleanup, R = reset. */
    static const struct {
        UINTN action;
        EFI_STATUS reasonStatus;
        EFI_RESET_TYPE resetType;
        EFI_STATUS result;
        const char *events[2];
    } cases[] = {
        {0, EFI_SUCCESS, EfiResetCold, EFI_DEVICE_ERROR, {"HR", "HCR"}},
        {1, EFI_SUCCESS, EfiResetShutdown, EFI_DEVICE_ERROR, {"HR", "HCR"}},
        /* Successful Fastboot reaches the common, already-disarmed handoff too. */
        {2, EFI_SUCCESS, EfiResetCold, EFI_DEVICE_ERROR, {"HBHR", "HCBHR"}},
        {2, EFI_ACCESS_DENIED, EfiResetCold, EFI_ACCESS_DENIED, {"HB", "HCB"}},
        {PAD2_POWER_ACTION_COUNT, EFI_SUCCESS, EfiResetCold, EFI_INVALID_PARAMETER, {"", ""}},
    };
    unsigned passed = 0;
    Boot.Hdr.HeaderSize = sizeof(Boot);
    Boot.ExitBootServices = coreExit;
    Boot.CalculateCrc32 = tableCrc;
    Runtime.ResetSystem = reset;
    assert(strcmp(Pad2PowerLabel(1), "Shut down") == 0);

    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        for (unsigned armed = 0; armed < 2; ++armed) {
            if (armed)
                assert(Pad2UsbArmHandoff(cleanup, Events) == EFI_SUCCESS);
            EventCount = 0;
            Events[0] = '\0';
            ReasonStatus = cases[i].reasonStatus;
            ExpectedReset = cases[i].resetType;
            assert(Pad2RunPowerAction(cases[i].action) == cases[i].result);
            assert(strcmp(Events, cases[i].events[armed]) == 0);

            if (armed && cases[i].result == EFI_INVALID_PARAMETER) {
                /* An invalid action must leave the original session usable. */
                assert(Boot.ExitBootServices == Pad2UsbExit);
                Pad2UsbChildReturned();
                assert(EventCount == strlen(cases[i].events[armed]) + 1);
                assert(Events[EventCount - 1] == 'C');
            }
            assert(Boot.ExitBootServices == coreExit);
            unsigned previousCount = EventCount;
            Pad2UsbChildReturned();
            assert(EventCount == previousCount);
            ++passed;
        }
    }
    printf("PASS: %u daily power-action cases\n", passed);
    return 0;
}

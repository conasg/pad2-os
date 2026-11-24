Current full RAM candidate — 2026-11-15

build/uefi-next-20261114/usb-power-boot-r21/ now contains the full offline-built
menu, explicit fresh/after-USB shutdown route, exact combined PMIC driver and
readable failure report. It also rejects older same-sized driver code before
startup or private calls. See qualification.json and NEXT-TEST.txt there.
It passes67 production menu sanitizer cases and actual source/FV/FFS, native
loading-envelope and expected unsigned-AVB comparisons. It has not been loaded
on the tablet. Installed v25 and the prepared r19 image remain unchanged.

Prior component-stage follow-up — 2026-11-15

Further integration evidence is in
build/uefi-next-20261114/shutdown-usb-integration-r1/.
It combines the receive fix, separate shutdown diagnostic export, exact r8
channel wait changes and existing USB-property hook. It passes318 complete
native RX/public-protocol cases at three image bases (including above4GiB),
36 exact transport-status/native-result diagnostic cases,56 USB transport
regressions and62 channel regressions. No full boot image was built.

The combined USB menu through r19 does not enable PAD2_SHUTDOWN_NOTIFY, so its
fresh Shut down action still calls ResetSystem without this delivery routine.
Connecting a qualified fresh/active-USB shutdown sequence and rendering the
new diagnostic report are required next; do not claim a menu shutdown fix.
The combined Clang19 build differs from the historical Apple21 driver. The
unchanged USB source reproduces the exact historical object under Apple21;
the new driver uses newly generated offsets and has its own complete replay.

The source adapter now owns a matching shutdown reply only while delivery is
active, and requires successful native receive-buffer return before success.
Unrelated/inactive RX continues through the original callback. This corrects
an error-handling gap in the historical comparison described below; it does
not establish the cause of the photographed hardware Compromised Data error.

test-native-rx-arm.py executes the actual original callback, parser and release
routine, mocking only transport methods/debug/Stall. It retains r3/r19 as
negative controls: both accept a valid ACK when the injected release fails but
the enclosing poll returns success. The revised adapter rejects that case.
152 cases at two load bases cover all three previous images plus the revised
adapter, including single return/no subsequent packet reads and inactive
forwarding. The existing28 adapter cases and host ASan/UBSan policy checks pass.
Evidence and executed sources:
build/uefi-next-20261114/shutdown-rx-release-r1/.

This is only a built offline driver. No full firmware candidate was packaged,
no tablet operation occurred, and installed v25 and the prepared r19 image are
unchanged. Package with separate send/poll/release/ACK diagnostics before any
new shutdown hardware test. Do not infer hardware qualification from replay.

Historical Pad2 delivery-checked shutdown comparison — RAM only, 2026-11-13

This is a candidate fix for missing charger notification, not a proven fix for
USB-connected restart. No tablet operations or installation are part of the
builder. Installed v25 remains the qualified daily boot image.

Findings from exact retained firmware and OTA modules:
- UEFI action goes straight to ResetSystem(Shutdown), mapped to PSCI SYSTEM_OFF.
- Qualcomm charger firmware has a 12-byte PMIC GLink shutdown notification:
  owner0x800a, type1, opcode0x47.
- Its old transport can return zero when disconnected, treats unrelated replies
  as completion, and has 8-bit TX counters compared with999 (unreachable limit).
- Actual retained OTA oplus_chg_v2 battery_chg_shutdown disables Type-C, disables
  VOOC PHY, conditionally cycles input suspend, and updates gauge state. Its
  battery_chg_ship_mode callback only sends opcode0x36 when explicitly enabled;
  it does not contain the generic0x47 notification from related public source.
  Thus copying the public source is NOT proof of the tablet's shutdown fix.
- Retained qcom-reboot-reason module only writes a named reason when passed a
  non-null command string; it does not establish a special power-off write.
- PMIC shutdown-type configuration exists in qpnp-power-on, but its complete
  stock-kernel caller/PSCI chain has not yet been established.

Implementation:
Pad2ShutdownDelivery.h is the bounded, host-tested delivery policy.
notification-gate.c adapts the exact pinned PmicGlinkDxe transport. It replaces
only the shutdown-notification entry and wraps RX observation; all unrelated
RX handling forwards through the original prologue. Existing broken generic
send/wait paths are bypassed for this notification, not globally rewritten.
TX buffer has static lifetime. Exactly one send, at most100 polls/10ms waits,
zero status from transmit and poll, live channel, TX completion and a matching
response are required. ACK layouts accepted: 12-byte header, or16-byte header
plus zero status; unknown layouts reject. Type must be1, owner0x800a, opcode0x47.
The protocol has no nonce; this checks message identity, not authentication or
remote power-policy execution. Transport calls themselves remain vendor code;
modeled bounded tests do not prove its hardware-level latency or DMA behavior.

Pad2ShutdownNotify.h invokes this only after explicit Shut down selection.
On any error it stops for physical reset, rather than entering an OS with a
possibly outstanding transfer. On success it shows 'Shutdown acknowledged.
Powering off.' for one second, then uses the existing shutdown service.
No Type-C property writes, ship mode, wake-register changes, firmware partition
writes or automatic slot changes are included in this first comparison.

Offline results:
- Host policy tests with ASan/UBSan; baseline power/menu tests pass.
- Actual ARM64 code:28 modeled cases at two image bases. Covers disconnected,
  send/poll errors, link loss, no reply, unrelated/wrong owner/type, negative or
  oversized response, short packets, missing TX completion, and valid ACKs.
- Full pinned firmware build passes. Native loader bounds pass at both ancillary
  sizes. AVB matches established unlocked OK_NOT_SIGNED/data-present contract.
- This does NOT verify that the tablet delivered or acknowledged anything yet.

Candidate:
  build/uefi-power-usb-20261113/shutdown-firmware-r1/candidate/
  pad2-v27-shutdown-notify-gzip-avb.img
  SHA256 a08b93868088ad3492808cbf8580a7a3615085d4b7159c6c16f822221bb428d9
Driver:
  shutdown-driver-r3/PmicGlinkDxe.shutdown-test.efi
  SHA256 6b7db3208834fe5ab4dba1bce520fa84879775f45f83826f8deddc8aa07e60ed
Builder retained volume pad2-uefi-storage-probe-4989945ff90d.
Detailed evidence: build/uefi-power-usb-20261113/shutdown-research/ and
shutdown-firmware-r1/{native-layout.json,avb-check.txt,arm-delivery-tests.json}.

Original hardware test procedure (now performed; result below): fresh full reboot to fastboot,
verify active slotB, one RAM boot. Keep the Mac cable connected, stop countdown,
select Shut down. Capture either acknowledgement then off/restart, or STOP and
status. Not-ready means no shutdown message sent; timeout is not a delivery pass.
If it stops, physical reset before any new RAM attempt. If acknowledged but it
restarts, investigate the separately identified Type-C cleanup next. Never flash
this candidate solely because the offline checks pass.

Hardware result: v27 returned NOT_READY before notification send. No ACK and no
shutdown attempted. Owner physically reset; slot B verified in fastboot.
The exact tested build omits GLinkDxe (DXE.inc labels it Crashes), while including
PmicGlinkDxe. Trace the dependency before any attempted transport enablement.
Clean-display v28 builds offline; it changes presentation only, not this failure.

Deferred LPASS-only comparison v29 now built offline. See
build/uefi-power-usb-20261113/shutdown-research/CHANNEL-RESULT.txt.
66 ARM modeled cases pass; loader/AVB checks pass. No tablet operation.
Historical GLink Crashes label is unexplained; QMP exclusion is scope reduction,
not proof of that crash cause. USB-connected power-off remains unqualified.

V29 hardware: native channel initialization returned Device Error; notification
not sent. V30 restores original intended wait budget using32-bit counters, adds
local SMEM validity checks and native error attribution.90 candidate ARM cases
and2 v29 regression controls pass. Details: shutdown-research/CHANNEL-WAIT-RESULT.txt.
This is a possible fix for the short-budget regression, not a proven explanation
of the hardware failure. Tablet remains in owner-reported fastboot; no commands.

#!/usr/bin/env python3
"""Build an isolated read-only storage stop-probe from retained v10 sources.

Network-disabled disposable build volume. Original source volume read-only.
No device tools. Requires prior source-reconciliation manifest with 39 file pins.
"""
import argparse
import hashlib
import json
import re
from pathlib import Path
import shutil
import subprocess
import sys
import uuid

BUILDER='sha256:05c89c3d38fd7dae7a62df9233daa28aa24d16ce9f3b89eac4dce93d9297bfc1'
BASELINE='d1ff604c2f921e71a87b3d06ed0ad16fd63ab2a161e19ef13b3739b5b9efc1f8'


INTEGRATED_PIN='9f99a10ade9b176c448eec71871962a89d7b754693665d4adba985e107855d50'

def run(args,**kwargs): return subprocess.run(args,check=True,text=True,**kwargs)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline',type=Path,help="ChatGPT's hand-made v10 image (legacy); or use --stock")
    parser.add_argument('--stock',type=Path,help='stock 1301 boot image: build the container with storage/make-container.py instead of --baseline')
    parser.add_argument('--mu-volume',default='pad2-uefi-menu-v10-20261111',help='Mu tree volume (uefi/menu/make-mu-tree.sh)')
    parser.add_argument('--source-manifest',type=Path,required=True)
    parser.add_argument('--output-dir',type=Path,required=True)
    parser.add_argument('--usb-pci-dma-driver',type=Path,help='pinned native streaming DMA copy adapter; RAM qualification only')
    parser.add_argument('--usb-host-assets',type=Path,help='source-built host stack for explicit deferred native host startup')
    parser.add_argument('--usb-power-driver',type=Path,help='pinned private charging transport for the complete RAM USB candidate')
    parser.add_argument('--dsp-stop-handshake',action='store_true',help='RAM-only owned SMP2P stop request and fresh acknowledgement before PAS')
    parser.add_argument('--scm-stop-observer',type=Path,help='exact RAM-only passive secure-call observer; requires USB power')
    parser.add_argument('--usb-proxy-driver',type=Path,help='pinned owned-ADSP timer/SSR guard required with USB power')
    parser.add_argument('--usb-menu',action='store_true',help='explicit USB fallback scan/launch and rescan; does not start host drivers')
    parser.add_argument('--standard',action='store_true',help='v17: standard EDK2 DiskIo/Partition/FAT discovery')
    parser.add_argument('--readonly-flush-driver',type=Path,help='v20: exact offline-qualified no-op-flush restricted driver')
    parser.add_argument('--file-probe-image',type=Path,help='v21: exact returning EFI child qualified in VM')
    parser.add_argument('--linux-file-boot',action='store_true',help='v22: retained menu with qualified Linux payloads read from ESP')
    parser.add_argument('--compact-payload',action='store_true',help='compact the external-Linux PAD2EFI3 payload')
    parser.add_argument('--external-linux',action='store_true',help='v23: V3 container and manifest-checked external Linux')
    parser.add_argument('--managed-entries',action='store_true',help='v24: read-only persistent entries and generic EFI menu')
    parser.add_argument('--boot-disk-only',action='store_true',help='v25: isolate firmware LUNs before standard storage discovery')
    parser.add_argument('--power-actions',action='store_true',help='v26: reboot and shutdown menu actions')
    parser.add_argument('--stock-ufs',action='store_true',help='v48: unmodified platform UFSDxe with ReadOnly media; native allow_kpoc Shut down')
    parser.add_argument('--stock-ufs-binary',choices=('silicium','vendor','integrated'),default='silicium',help='integrated (use this): UFSDxe.patched.efi with v47 integration patches, no TrustZone listeners, no write gates; silicium: as shipped (hangs Android after EBS); vendor: original UFSDxe.efi (dies on start)')
    parser.add_argument('--fast-start',action='store_true',help='leave out the duplicate QcomChargerDxe/ChargerExDxe and the shim splash blank (patch-fast-start.py)')
    parser.add_argument('--boot-profile',action='store_true',help='timing build: shim/SEC/DXE/menu timings exported to Linux (patch-profile.py); diagnostic RAM boots only')
    parser.add_argument('--boot-mode-policy',action='store_true',help='v47: hand non-menu ABL boots (charger, rtc, crash) straight to Android; report Android-data rejection reason')
    parser.add_argument('--shutdown-notify-driver',type=Path,help='v27: pinned delivery-checked shutdown notification RAM comparison')
    parser.add_argument('--usb-session-log',action='store_true',help='diagnostic, needs gate r6: USB session log screen before an OS starts and chboot.usblog= on the Linux command line')
    parser.add_argument('--usb-charger-on-demand',action='store_true',help='with --fast-start and USB: leave QcomChargerDxe/ChargerExDxe out of the boot and start them only when Removable disks is chosen')
    parser.add_argument('--usb-charger-ex-only',action='store_true',help='experiment: on demand, start only ChargerExDxe (the USB power controller)')
    parser.add_argument('--oneplus-splash',action='store_true',help='show the stock OnePlus starting splash for Android and the version without Android branding for Linux')
    parser.add_argument('--exception-report',action='store_true',help='print X0/X1/LR/SP and ESR/FAR/ELR on the framebuffer when an exception stops the firmware')
    parser.add_argument('--clean-display',action='store_true',help='top-left diagnostics without raw stage overlays; bottom startup indicator')
    parser.add_argument('--shutdown-channel-driver',type=Path,help='v29: deferred LPASS-only charging transport; terminal shutdown test only')
    parser.add_argument('--firmware-load-probe',action='store_true',help='terminal native firmware loading with PMIC transition and readback; RAM-only, no shutdown')
    parser.add_argument('--firmware-source-probe',action='store_true',help='qualify private RAM filesystem and native configuration without loading firmware')
    parser.add_argument('--firmware-preflight-dir',type=Path,help='read-only RAM firmware and SDAM state preflight; never starts firmware')
    parser.add_argument('--vcs-driver',type=Path,help='terminal deferred restricted power initialization probe')
    parser.add_argument('--firmware-power-off',action='store_true',help='after verified connection require shutdown acknowledgement then power off')
    parser.add_argument('--pmic-os-byte-load',action='store_true',help='qualified narrow PMIC transition followed by guarded firmware loading')
    parser.add_argument('--pmic-os-byte-probe',action='store_true',help='terminal single-byte transition; no firmware startup')
    parser.add_argument('--vcs-firmware-start',action='store_true',help='continue qualified VCS startup into guarded firmware loading')
    args=parser.parse_args(); out=args.output_dir.resolve()
    if args.usb_pci_dma_driver and not args.usb_power_driver:parser.error('DMA qualification requires the complete USB power candidate')
    if args.scm_stop_observer and not args.usb_power_driver:parser.error('SCM observer requires explicit USB power candidate')
    if bool(args.usb_power_driver)!=bool(args.usb_proxy_driver):parser.error('USB power and proxy guards must be supplied together')
    if args.dsp_stop_handshake and not args.usb_power_driver: parser.error('DSP stop handshake requires RAM USB power candidate')
    if args.usb_power_driver:
        if not (args.usb_host_assets and args.pmic_os_byte_load and args.vcs_firmware_start and args.firmware_load_probe and args.firmware_source_probe and args.shutdown_channel_driver):parser.error('USB power requires the full qualified firmware startup path')
        if args.firmware_power_off or args.pmic_os_byte_probe or args.shutdown_notify_driver:parser.error('USB power excludes standalone shutdown/byte probes')
        args.shutdown_notify_driver=args.usb_power_driver
    if args.usb_host_assets and (not args.usb_menu or not args.boot_disk_only or args.shutdown_notify_driver and not args.usb_power_driver): parser.error('USB host requires isolated USB managed menu, excludes shutdown research path')
    if args.firmware_load_probe and not (args.firmware_source_probe and args.shutdown_channel_driver):
        parser.error('controlled loading requires source qualification and bounded channel driver')
    if args.firmware_source_probe and not args.firmware_preflight_dir:
        parser.error('source probe requires verified firmware bundle')
    if args.firmware_preflight_dir and not (args.external_linux and args.managed_entries and args.boot_disk_only and args.power_actions and args.shutdown_notify_driver and args.clean_display):
        parser.error('firmware preflight requires qualified external menu and clean diagnostic display')
    if args.vcs_driver and not args.firmware_load_probe: parser.error('VCS probe requires firmware-load guards')
    if args.firmware_power_off and not args.pmic_os_byte_load: parser.error('power-off requires verified combined startup')
    if args.pmic_os_byte_load and (not args.vcs_firmware_start or args.pmic_os_byte_probe): parser.error('combined byte/load requires power setup and excludes terminal byte-only probe')
    if args.pmic_os_byte_probe and not args.vcs_firmware_start: parser.error('OS-byte probe requires qualified power setup')
    if args.vcs_firmware_start and not args.vcs_driver: parser.error('combined test requires restricted VCS driver')
    channel_observed=False
    channel_fifo_observed=False
    channel_lookup_observed=False
    channel_pairs={
      'a0805c186142a3a1e37c3a030a6d8aa59ee0ff5dbe4bc9893ca8aca24b49fac3':('68aad4be7def5879218086cb0894a27cedeafacbeb45f644ae7ece9fb446a79f',63088),
      '810e3ec3d73f01a8b01f355c32d9689b4faa88b41b214faa2cb79790412a78cf':('68aad4be7def5879218086cb0894a27cedeafacbeb45f644ae7ece9fb446a79f',62976),
      'be6882a8a71563093d1b3616997ed16ad6fb8d13b8f00c713ded46f962c8fd3a':('0f36aaa9a09e86f8b97b6eedb60ee04d8d79537d040e63ac2ff0e451d5c4356c',None),
      'beef1f68c11e597eeae6052379fac9f399366aa73273ff8983ae0d4560ecbe21':('68aad4be7def5879218086cb0894a27cedeafacbeb45f644ae7ece9fb446a79f',62624),
    }
    if args.shutdown_channel_driver:
        channel=args.shutdown_channel_driver.read_bytes()
        channel_pair=channel_pairs.get(hashlib.sha256(channel).hexdigest())
        if channel_pair is None:parser.error('shutdown channel identity mismatch')
        if args.usb_power_driver:
            if hashlib.sha256(channel).hexdigest()!='a0805c186142a3a1e37c3a030a6d8aa59ee0ff5dbe4bc9893ca8aca24b49fac3':parser.error('USB requires the qualified r8 LPASS channel')
            power_pin=hashlib.sha256(args.usb_power_driver.read_bytes()).hexdigest()
            if power_pin not in ('4781f39321cebca31fe84497e185628847867fca4d9f1b37cfe1900da13e75d3',
                                  '2daa3cbd89d4c3befb96409b264c5b6e85c0552be39965ccc8988877d3305f88',
                                  '551df7fa1ddea529396937552dfc1f8b81d837daa61e0416fbec3ca9d3e2382f',
                                  'a0abc469151161efb8d6f296bb6ad94789eb4af2b77ed3f524f83f26bb83ad1c',
                                  '8190b2ae4f977c152712042f11fe0215357c407c9cd16f7b14d2b7de98cdd67a',
                                  '291d1e960c6298eed1624cd0bd2fb561fd8b00255e5579b60f713eab8d32c203'):
                parser.error('unqualified USB power/notification identity')
            channel_pair=(power_pin,63088)
        channel_observed=channel_pair[1] is not None
        channel_lookup_observed=hashlib.sha256(channel).hexdigest()=='a0805c186142a3a1e37c3a030a6d8aa59ee0ff5dbe4bc9893ca8aca24b49fac3'
        channel_fifo_observed=channel_lookup_observed or hashlib.sha256(channel).hexdigest()=='810e3ec3d73f01a8b01f355c32d9689b4faa88b41b214faa2cb79790412a78cf'
    if args.shutdown_channel_driver and (not args.shutdown_notify_driver or not args.clean_display):
        parser.error("channel comparison requires bounded notification driver and clean display")
    if args.clean_display and not args.power_actions:
        parser.error('clean display requires the power-action managed menu')
    if args.shutdown_notify_driver and not args.power_actions:
        parser.error('shutdown comparison requires power actions')
    if args.fast_start and not args.boot_mode_policy:
        parser.error('fast start layers on the boot-mode policy candidate')
    if args.boot_profile and not args.boot_mode_policy:
        parser.error('the timing build layers on the boot-mode policy candidate')
    if args.boot_mode_policy and not args.power_actions:
        parser.error('boot-mode policy requires the power-action managed menu')
    if args.boot_mode_policy and not args.usb_power_driver and (args.shutdown_notify_driver or args.usb_host_assets or args.usb_menu):
        parser.error('boot-mode policy candidate excludes shutdown-notification and USB research paths')
    if (args.usb_charger_on_demand or args.usb_charger_ex_only) and not (args.fast_start and args.usb_power_driver and args.stock_ufs):
        parser.error('--usb-charger-on-demand needs --fast-start, --stock-ufs and the USB power path')
    if args.usb_session_log and not args.usb_power_driver:
        parser.error('--usb-session-log needs the USB power path')
    if args.usb_charger_ex_only and not args.usb_charger_on_demand:
        parser.error('--usb-charger-ex-only refines --usb-charger-on-demand')
    if args.boot_mode_policy and args.usb_power_driver and not args.stock_ufs:
        parser.error('USB on the daily menu requires --stock-ufs (native Shut down after USB cleanup)')
    if args.power_actions and not args.boot_disk_only:
        parser.error('power actions require the isolated main-disk managed menu')
    if args.boot_disk_only and not args.managed_entries:
        parser.error('boot disk isolation requires managed entries')
    if args.managed_entries and not args.external_linux:
        parser.error('managed entries require external Linux')
    if args.external_linux and not args.linux_file_boot:
        parser.error('external Linux requires Linux file boot')
    if args.linux_file_boot and (not args.standard or not (args.readonly_flush_driver or args.stock_ufs) or args.file_probe_image):
        parser.error('Linux file boot requires corrected standard storage, without the returning child probe')
    if args.stock_ufs and (args.readonly_flush_driver or not args.boot_mode_policy):
        parser.error('--stock-ufs replaces --readonly-flush-driver and requires --boot-mode-policy')
    if out.exists(): parser.error('refusing existing output')
    if (args.baseline is None)==(args.stock is None):
        parser.error('give exactly one of --baseline and --stock')
    if args.baseline and hashlib.sha256(args.baseline.read_bytes()).hexdigest()!=BASELINE:
        parser.error('baseline identity mismatch')
    manifest=json.loads(args.source_manifest.read_text())
    if not manifest['allMappedSourcesEqual'] or len(manifest['sources'])!=39:
        parser.error('unexpected source reconciliation')
    out.mkdir(parents=True)
    here=Path(__file__).resolve().parent
    driver=here.parent.parent.parent/'build/uefi-storage-20261112/restricted-driver/UFSDxe.discovery-only.efi'
    driver_pin='6d22680fbd1e3138547a973297e0f458f9d06a8d6b37d69371c2de70bcbb2f0a'
    if args.readonly_flush_driver:
        if not args.standard: parser.error('flush correction requires standard discovery')
        driver=args.readonly_flush_driver
        driver_pin='978cf354d743cfaa1ad9e7928b1135b4c7419fbafee23bf6e8e1052c1aae61ba'
    if args.stock_ufs:
        # Unmodified Mu-Silicium binary (only its upstream "UFS Sleep -> Wakeup" patch).
        if args.stock_ufs_binary=='vendor':
            driver=here.parent.parent/'Binaries-eea/QcomPkg/Drivers/UFSDxe/UFSDxe.efi'
            driver_pin='818f6726607fdef86f1db745a9949773357db13892d969fe5d5d0d6b7060cbf1'
        else:
            driver=here.parent.parent/'Binaries-eea/QcomPkg/Drivers/UFSDxe/UFSDxe.patched.efi'
            driver_pin='964ee3a32a8825a78ae4567413bafe188bb6242eed82a3a63976217bcc1b2276'
    data=driver.read_bytes()
    if hashlib.sha256(data).hexdigest()!=driver_pin:
        raise RuntimeError('restricted driver identity mismatch')
    if args.stock_ufs and args.stock_ufs_binary=='integrated':
        # The integration subset of v47's qualified restricted driver
        # (build-ufs-restricted.py), without any of its write gates: no
        # TrustZone RPMB/GPT listeners, RPMB protocol, WP notification or async
        # events, which must not outlive the menu into Android's kernel.
        import struct
        b=bytearray(data)
        def put(rva,before,after):
            assert struct.unpack_from('<I',b,rva)[0]==before,hex(rva)
            struct.pack_into('<I',b,rva,after)
        put(0x4228,0xb00000a0,0x900000f5) # adrp x21,0x20000 (as init_tail)
        put(0x422c,0x910223e1,0x140000ee) # b 0x45e4: skip WP/RPMB/listeners/async setup
        put(0x39ec,0xa9be7bfd,0xd65f03c0) # listener notification callback: ret
        put(0x3f48,0x9109a063,0xaa1f03e3) # global handle: no private protocols
        put(0x41c8,0xa90027fb,0xaa1f03e5) # per LUN: BlockIo + DevicePath only
        data=bytes(b)
        if hashlib.sha256(data).hexdigest()!=INTEGRATED_PIN:
            raise RuntimeError('integrated driver identity: '+hashlib.sha256(data).hexdigest())
    ignored = ['__pycache__'] if args.oneplus_splash else ['__pycache__','Pad2Splash.h']
    shutil.copytree(here,out/'storage-sources',ignore=shutil.ignore_patterns(*ignored))
    if not args.oneplus_splash:
        # Keep the staged daily menu header byte-identical, including line numbers.
        menu = out/'storage-sources/Pad2ManagedMenu.h'
        menu.write_bytes(re.sub(rb'^#ifdef PAD2_ONEPLUS_SPLASH\n.*?^#endif\n',
                                b'', menu.read_bytes(), flags=re.MULTILINE | re.DOTALL))
    if args.shutdown_notify_driver:
        notify=args.shutdown_notify_driver.read_bytes()
        notify_pin=channel_pair[0] if args.shutdown_channel_driver else '6b7db3208834fe5ab4dba1bce520fa84879775f45f83826f8deddc8aa07e60ed'
        if hashlib.sha256(notify).hexdigest()!=notify_pin:
            raise RuntimeError('shutdown driver identity mismatch')
        (out/'PmicGlinkDxe.shutdown-test.efi').write_bytes(notify)
        shutil.copy2(here.parent/'shutdown/Pad2ShutdownNotify.h',out/'storage-sources/Pad2ShutdownNotify.h')
    if args.shutdown_channel_driver:
        channel=args.shutdown_channel_driver.read_bytes()
        shutil.copy2(here.parent/'shutdown/Pad2ShutdownChannel.h',out/'storage-sources/Pad2ShutdownChannel.h')
        (out/'storage-sources/Pad2ShutdownChannelImage.h').write_text((('#define PAD2_SHUTDOWN_REPORT_RVA %d\n'%channel_pair[1]) if channel_observed else '')+'STATIC CONST UINT8 Pad2ShutdownChannelImage[] = {'+','.join('0x%02x'%v for v in channel)+'};\n')
    if args.firmware_preflight_dir:
        bundle=(args.firmware_preflight_dir/'firmware.bin').read_bytes()
        if hashlib.sha256(bundle).hexdigest()!='af54226fd02d20c48b655a39d49ccd1e1d6e2d1d257978ebdb51b09885469dac':
            raise RuntimeError('original unit firmware bundle identity mismatch')
        shutil.copy2(args.firmware_preflight_dir/'Pad2FirmwareSourceData.h',out/'storage-sources/Pad2FirmwareSourceData.h')
        for name in ['Pad2FirmwarePreflight.h','Pad2FirmwareRamFs.h','Pad2FirmwareSourceProbe.h','Pad2FirmwareLoad.h','Pad2FirmwareLoadPolicy.h']:
            shutil.copy2(here.parent/'shutdown'/name,out/'storage-sources'/name)
    if args.vcs_driver:
        import importlib.util
        spec=importlib.util.spec_from_file_location('vcs',here.parent/'shutdown/prepare-vcs-lpi-driver.py');mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
        expected=mod.restrict((here.parent.parent/'Binaries-eea/QcomPkg/Drivers/VcsDxe/VcsDxe.efi').read_bytes(),True)
        if args.vcs_driver.read_bytes()!=expected: raise RuntimeError('VCS identity mismatch')
        for name in ['Pad2VcsDeferred.h','Pad2VcsRegistry.h','Pad2NativeService.h','Pad2OsByte.h','Pad2OsBytePolicy.h','Pad2OsMemory.h','Pad2FirmwareCombinedPolicy.h','Pad2FirmwarePowerOff.h']: shutil.copy2(here.parent/'shutdown'/name,out/'storage-sources'/name)
        (out/'storage-sources/Pad2VcsImage.h').write_text('STATIC CONST UINT8 Pad2VcsImage[]={'+','.join(str(x) for x in expected)+'};\n')
        h=out/'storage-sources/Pad2FirmwareLoad.h';h.write_text(('#define PAD2_FIRMWARE_POWER_OFF 1\n' if args.firmware_power_off else '')+('#define PAD2_OS_BYTE_LOAD 1\n' if args.pmic_os_byte_load else '')+('#define PAD2_OS_BYTE_PROBE 1\n' if args.pmic_os_byte_probe else '')+('#define PAD2_VCS_CONTINUE_LOAD 1\n' if args.vcs_firmware_start else '')+'#define PAD2_VCS_DEFERRED_PROBE 1\n'+h.read_text())
    if args.usb_menu:
        if not args.managed_entries: parser.error('USB menu requires managed entries')
        for name in ['Pad2UsbMenu.h','Pad2UsbPath.h','UsbBootAudit.c']: shutil.copy2(here.parent/'usb'/name,out/'storage-sources'/name)
    if args.usb_host_assets:
        shutil.copy2(here.parent/'usb/Pad2UsbHost.h',out/'storage-sources/Pad2UsbHost.h')
        shutil.copy2(here.parent/'shutdown/Pad2NativeService.h',out/'storage-sources/Pad2NativeService.h')
        run([sys.executable,str(here.parent/'usb/prepare-host-images.py'),'--assets',str(args.usb_host_assets.resolve()),'--native',str(here.parent.parent/'Binaries-eea/QcomPkg/Drivers'),'--output',str(out/'storage-sources/Pad2UsbHostImages.h')]+(['--pci-dma',str(args.usb_pci_dma_driver.resolve())] if args.usb_pci_dma_driver else []))
        if args.usb_charger_on_demand:
            # Pinned Qualcomm charger drivers, embedded for loading on demand (Pad2UsbHost.h).
            drivers=here.parent.parent/'Binaries-eea/QcomPkg/Drivers'
            lines=[]
            for sym,rel,pin in [('Pad2UsbChargerImage','QcomChargerDxe/QcomChargerDxeLA.efi','9435cfdbc7d9d3ee600a7b6c8f9832d07a77b9b1a8dbc736a4c98ba389944065'),
                                ('Pad2UsbChargerExImage','ChargerExDxe/ChargerExDxe.efi','ee463b1eecc6195f7e89ca5185f0920b630a8e960ec43ed1c7ef5d3f710f3992')]:
                blob=(drivers/rel).read_bytes()
                if hashlib.sha256(blob).hexdigest()!=pin:parser.error('charger driver identity mismatch: '+rel)
                if sym=='Pad2UsbChargerImage' and args.usb_charger_ex_only:continue
                lines.append('STATIC CONST UINT8 '+sym+'[]={'+','.join(str(b) for b in blob)+'};')
            (out/'storage-sources/Pad2UsbChargerImages.h').write_text('\n'.join(lines)+'\n')
    if args.usb_power_driver:
        for name in ['isolate-dsp-stop.py','Pad2DspIpcRoute.h','Pad2DspStop.h','Pad2DspStopPolicy.h','Pad2ScmObserver.h','Pad2UsbNativeRelease.h','Pad2UsbTrace.h','Pad2UsbTraceUi.h','Pad2UsbPortSnapshot.h','Pad2UsbPortAuditUi.h','Pad2UsbPower.h','Pad2UsbPowerSession.h','Pad2UsbPlug.h','Pad2UsbHostQuiesce.h','Pad2UsbPowerTypes.h','Pad2UsbPilStop.h','Pad2UsbOsRestore.h','Pad2UsbOsRestorePolicy.h','Pad2UsbHandoff.h','Pad2UsbShutdown.h']:shutil.copy2(here.parent/'usb'/name,out/'storage-sources'/name)
        run([sys.executable,str(here.parent/'usb/prepare-power-native.py'),'--power',str(args.usb_power_driver.resolve()),'--proxy',str(args.usb_proxy_driver.resolve()),'--output',str(out/'storage-sources/Pad2UsbPowerNativeOffsets.h')]+(['--scm',str(args.scm_stop_observer.resolve())] if args.scm_stop_observer else [])+(['--dsp-stop-handshake'] if args.dsp_stop_handshake else [])+(['--session-log'] if args.usb_session_log else []))
        shutil.copy2(args.usb_proxy_driver,out/'PILProxyDxe.usb-guard.efi')
        if args.scm_stop_observer:shutil.copy2(args.scm_stop_observer,out/'ScmDxeCompat.stop-observer.efi')
    shutil.copy2(here.parent/'Pad2Payload.h' ,out/'storage-sources/Pad2Payload.h')
    shutil.copy2(here.parent/'Pad2MenuPolicy.h',out/'storage-sources/Pad2MenuPolicy.h')
    if args.boot_profile:
        for name in ['Pad2BootProfile.h','Pad2ProfileDispatcher.h']:shutil.copy2(here.parent/'profiling'/name,out/'storage-sources'/name)
    if args.file_probe_image:
        if not args.standard or not args.readonly_flush_driver: parser.error('file probe requires corrected standard storage')
        child=args.file_probe_image.read_bytes()
        if not 512<=len(child)<=65536 or child[:2]!=b'MZ': parser.error('unexpected child image')
        (out/'PROBE.EFI').write_bytes(child)
        (out/'Pad2FileProbeImage.h').write_text('STATIC CONST UINT8 Pad2FileProbeImage[]={'+','.join(str(b) for b in child)+'};\n')
    (out/'Pad2RestrictedDriver.h').write_text('STATIC CONST UINT8 Pad2RestrictedDriver[] = {\n'+','.join('0x%02x'%v for v in data)+'\n};\n')
    if args.standard:
        # Reuse exact source-built PE modules from the independently reproduced
        # v16 build, but embed as inert data, never dispatchable FV modules.
        assets=here.parent.parent.parent/'build/uefi-standard-storage-r2-20261112/extracted'
        pins=[('DiskIo','961578fe-b6b7-44c3-af35-6bc705cd2b1f','02561bf2ee51bacefcbb637c777aebec3cc38ed9c0c72eba182c2ec4d26e3f13'),
              ('Partition','1fa1f39e-feff-4aae-bd7b-38a070a3b609','18809bd76ca79e5ea0c6bc6ccd9d9a7976f62182851d6f94b9d3daaca3e6ee45'),
              ('Fat','6b38f7b4-ad98-40e9-9093-aca2b5a253c4','6d70950ef5cdee87d870849f5f8875f104d61c292b281e34207e218daf6e5a94')]
        header=[]
        for name,guid,digest in pins:
            matches=list(assets.rglob('file-'+guid+'/section0.pe'))
            assert len(matches)==1
            blob=matches[0].read_bytes()
            assert hashlib.sha256(blob).hexdigest()==digest
            (out/(name+'.efi')).write_bytes(blob)
            header.append('STATIC CONST UINT8 Pad2'+name+'Driver[] = {'+','.join('0x%02x'%b for b in blob)+'};')
        (out/'Pad2StandardDrivers.h').write_text('\n'.join(header)+'\n')
        (out/'standard-driver-pins.json').write_text(json.dumps(pins,indent=2)+'\n')
    shutil.copy2(args.source_manifest,out/'source-reconciliation.json')
    volume='pad2-uefi-storage-probe-'+uuid.uuid4().hex[:12]
    run(['docker','volume','create',volume],capture_output=True)
    with (out/'clone.log').open('w') as log:
        run(['docker','run','--rm','--network','none',
             '-v',args.mu_volume+':/baseline:ro','-v',volume+':/work',
             BUILDER,'bash','-lc','cp -a /baseline/. /work/'],stdout=log,stderr=subprocess.STDOUT)
    if args.stock:
        with (out/'caihong.dtb').open('wb') as f:
            run(['docker','run','--rm','--network','none','-v',volume+':/work:ro',BUILDER,
                 'cat','/work/uefi/Resources/DTBs/caihong.dtb'],stdout=f)
    script='''set -euo pipefail
cd /work/uefi
python3 - <<'CHECK'
import json,hashlib
from pathlib import Path
manifest=json.loads(Path('/out/source-reconciliation.json').read_text())
for row in manifest['sources']:
    if '__pycache__' in row['builder']:continue  # generated by an earlier build, not source
    path=Path('/work/uefi')/row['builder']
    assert hashlib.sha256(path.read_bytes()).hexdigest()==row['builderSHA256'],str(path)
print('All 39 retained source pins verified')
CHECK
python3 - <<'PATCH'
from pathlib import Path
import shutil
import os
lib=Path('Silicon/Silicium/SiliciumPkg/Library/BootManagerLib')
shutil.copy2('/storage/Pad2StorageProbe.h',lib/'Pad2StorageProbe.h')
shutil.copy2('/out/Pad2RestrictedDriver.h',lib/'Pad2RestrictedDriver.h')
p=lib/'Pad2RamBoot.c';s=p.read_text()
# Compile a dedicated stop-probe translation unit. Do not merely insert a
# non-returning call before the old OS-selection body: remove that body entirely.
a=s.index('STATIC VOID Pad2Message (CHAR16 *Text) {')
b=s.index('STATIC EFI_STATUS EFIAPI Pad2LoadInitrd',a)
messages=s[a:b].replace('No internal filesystem has been opened.',
                        'Probe stopped. Physical reset required.')
a=s.index('STATIC VOID Pad2CheckDebugReservations(VOID) {')
b=s.index('STATIC VOID Pad2BootMenu (VOID) {',a)
reservations=s[a:b]
standard=os.environ.get('PAD2_STANDARD')=='1'
prefix=''
if os.environ.get('PAD2_BOOT_DISK_ONLY')=='1':
    prefix+='#define PAD2_BOOT_DISK_ONLY 1\\n'
    shutil.copy2('/storage/Pad2BootDisk.h',lib/'Pad2BootDisk.h')
if standard:
    prefix+='#define PAD2_STANDARD_STORAGE_PROBE 1\\n'
    for name in ['Pad2StandardStorageProbe.h','Pad2Gpt.h','Pad2BootStore.h','Pad2LoadOption.h']:
        shutil.copy2('/storage/'+name,lib/name)
    shutil.copy2('/out/Pad2StandardDrivers.h',lib/'Pad2StandardDrivers.h')
    shutil.copy2('/storage/Pad2DeferredStorage.h',lib/'Pad2DeferredStorage.h')
    if os.environ.get('PAD2_FILE_PROBE')=='1':
        prefix+='#define PAD2_FILE_EXECUTION_PROBE 1\\n'
        for name in ['Pad2FileProbe.h','Pad2FileProbeContract.h']:
            shutil.copy2('/storage/'+name,lib/name)
        shutil.copy2('/out/Pad2FileProbeImage.h',lib/'Pad2FileProbeImage.h')
if os.environ.get('PAD2_LINUX_FILES')=='1':
    prefix+='#define PAD2_LINUX_FILE_BOOT 1\\n'
    shutil.copy2('/storage/Pad2LinuxFiles.h',lib/'Pad2LinuxFiles.h')
    shutil.copy2('/storage/Pad2ReadExactFile.h',lib/'Pad2ReadExactFile.h')
    s=s.replace('No internal filesystem has been opened.','Linux file boot stopped. Physical reset required.')
    needle='STATIC VOID Pad2BootMenu (VOID) {'
    assert s.count(needle)==1
    s=s.replace(needle,prefix+'#include "Pad2StorageProbe.h"\\n#include "Pad2LinuxFiles.h"\\n'+needle)
    s=s.replace('EFI_HANDLE InitrdHandle = NULL, Child = NULL;',
      'EFI_HANDLE InitrdHandle = NULL, Child = NULL;\\n  EFI_DEVICE_PATH_PROTOCOL *KernelPath = NULL;')
    needle='  Status = gBS->InstallConfigurationTable(&mPad2FdtGuid, Dtb);'
    assert s.count(needle)==1
    s=s.replace(needle,
      '  if (Choice == 0) {\\n'
      '    EFI_HANDLE Esp=Pad2StorageProbe();\\n'
      '    Pad2PrepareLinuxFiles(Esp,&Dtb,&Command,KernelBytes,CommandBytes);\\n'
      '    KernelPath=FileDevicePath(Esp,mPad2LinuxKernelName);\\n'
      '    if(KernelPath==NULL)Pad2Stop(L"Linux kernel device path",EFI_OUT_OF_RESOURCES);\\n'
      '  }\\n'+needle)
    needle='gBS->LoadImage(FALSE, gImageHandle, NULL, Kernel, KernelBytes, &Child)'
    assert s.count(needle)==1
    s=s.replace(needle,'gBS->LoadImage(FALSE, gImageHandle, KernelPath, KernelPath ? NULL : Kernel, KernelPath ? 0 : KernelBytes, &Child)')
else:
    s=('#include <Library/BaseMemoryLib.h>\\n'+messages+reservations+
       prefix+'#include "Pad2StorageProbe.h"\\n'+
       'STATIC VOID Pad2BootMenu(VOID) { Pad2StorageProbe(); for (;;) CpuDeadLoop(); }\\n')
if os.environ.get('PAD2_USB_CHARGER_ON_DEMAND')=='1':
    shutil.copy2('/storage/Pad2UsbChargerImages.h',lib/'Pad2UsbChargerImages.h')
    s='#define PAD2_USB_CHARGER_ON_DEMAND 1\\n'+('#define PAD2_USB_CHARGER_EX_ONLY 1\\n' if os.environ.get('PAD2_USB_CHARGER_EX_ONLY')=='1' else '')+s
if os.environ.get('PAD2_ONEPLUS_SPLASH')=='1':
    shutil.copy2('/storage/Pad2Splash.h',lib/'Pad2Splash.h')
    s='#define PAD2_ONEPLUS_SPLASH 1\\n'+s
p.write_text(s)
PATCH
if [ "${PAD2_SHUTDOWN_NOTIFY:-0}" = 1 ] || [ "${PAD2_USB_FIRMWARE:-0}" = 1 ]; then
  cp /out/PmicGlinkDxe.shutdown-test.efi Binaries/caihong/QcomPkg/Drivers/PmicGlinkDxe/PmicGlinkDxe.efi
fi
if [ "${PAD2_SCM_OBSERVER:-0}" = 1 ]; then
  cp /out/ScmDxeCompat.stop-observer.efi Binaries/caihong/QcomPkg/Drivers/TzDxe/ScmDxeCompat.efi
fi
if [ "${PAD2_USB_FIRMWARE:-0}" = 1 ]; then
  cp /out/PILProxyDxe.usb-guard.efi Binaries/caihong/QcomPkg/Drivers/PILProxyDxe/PILProxyDxe.efi
fi
if [ "${PAD2_EXTERNAL_LINUX:-0}" = 1 ]; then python3 /storage/patch-external-linux.py; fi
if [ "${PAD2_MANAGED_ENTRIES:-0}" = 1 ]; then python3 /storage/patch-managed-menu.py; fi
if [ "${PAD2_CLEAN_DISPLAY:-0}" = 1 ]; then python3 /storage/patch-clean-display.py; fi
if [ "${PAD2_EXCEPTION_REPORT:-0}" = 1 ]; then python3 /storage/patch-exception-report.py; fi
if [ "${PAD2_BOOT_MODE_POLICY:-0}" = 1 ]; then python3 /storage/patch-boot-mode.py; fi
if [ "${PAD2_FAST_START:-0}" = 1 ]; then python3 /storage/patch-fast-start.py; fi
if [ "${PAD2_BOOT_PROFILE:-0}" = 1 ]; then python3 /storage/patch-profile.py; fi
export SOURCE_DATE_EPOCH=1794398400
export CLANGPDB_AARCH64_PREFIX=aarch64-linux-gnu-
rm -rf Build/caihongPkg
/work/venv/bin/python build_uefi.py -d caihong -r RELEASE
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd /out/
cp Build/caihongPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd-bootshim /out/
git diff --binary > /out/mu.patch
git -C Mu_Basecore diff --binary > /out/basecore.patch
'''
    with (out/'build.log').open('w') as log:
        run(['docker','run','--rm','--network','none','-v',volume+':/work',
             '-e','PAD2_SCM_OBSERVER='+('1' if args.scm_stop_observer else '0'),
             '-e','PAD2_USB_FIRMWARE='+('1' if args.usb_power_driver else '0'),
             '-e','PAD2_USB_HOST='+('1' if args.usb_host_assets else '0'),
             '-e','PAD2_USB_MENU='+('1' if args.usb_menu else '0'),
             '-e','PAD2_STANDARD='+('1' if args.standard else '0'),
             '-e','PAD2_FILE_PROBE='+('1' if args.file_probe_image else '0'),
             '-e','PAD2_FIRMWARE_LOAD_PROBE='+('1' if args.firmware_load_probe else '0'),
             '-e','PAD2_FIRMWARE_SOURCE_PROBE='+('1' if args.firmware_source_probe else '0'),
             '-e','PAD2_FIRMWARE_PREFLIGHT='+('1' if args.firmware_preflight_dir else '0'),
             '-e','PAD2_SHUTDOWN_NOTIFY='+('1' if args.shutdown_notify_driver and not args.usb_power_driver else '0'),
             '-e','PAD2_SHUTDOWN_CHANNEL='+('1' if args.shutdown_channel_driver else '0'),
             '-e','PAD2_CLEAN_DISPLAY='+('1' if args.clean_display else '0'),
             '-e','PAD2_ONEPLUS_SPLASH='+('1' if args.oneplus_splash else '0'),
             '-e','PAD2_USB_CHARGER_ON_DEMAND='+('1' if args.usb_charger_on_demand else '0'),
             '-e','PAD2_USB_CHARGER_EX_ONLY='+('1' if args.usb_charger_ex_only else '0'),
             '-e','PAD2_EXCEPTION_REPORT='+('1' if args.exception_report else '0'),
             '-e','PAD2_POWER_ACTIONS='+('1' if args.power_actions else '0'),
             '-e','PAD2_BOOT_MODE_POLICY='+('1' if args.boot_mode_policy else '0'),
             '-e','PAD2_BOOT_PROFILE='+('1' if args.boot_profile else '0'),
             '-e','PAD2_FAST_START='+('1' if args.fast_start else '0'),
             '-e','PAD2_STOCK_UFS='+('1' if args.stock_ufs else '0'),
             '-e','PAD2_BOOT_DISK_ONLY='+('1' if args.boot_disk_only else '0'),
             '-e','PAD2_MANAGED_ENTRIES='+('1' if args.managed_entries else '0'),
             '-e','PAD2_EXTERNAL_LINUX='+('1' if args.external_linux else '0'),
             '-e','PAD2_LINUX_FILES='+('1' if args.linux_file_boot else '0'),
             '-v',str(out/'storage-sources')+':/storage:ro',
             '-v',str(out)+':/out',
             BUILDER,'bash','-lc',script],stdout=log,stderr=subprocess.STDOUT)
    container=args.baseline.resolve() if args.baseline else out/'container.img'
    if args.stock:
        if not args.external_linux: parser.error('--stock supports the external-Linux packaging only')
        with (out/'container.log').open('w') as log:
            run([sys.executable,str(here/'make-container.py'),'--stock',str(args.stock.resolve()),
                 '--dtb',str(out/'caihong.dtb'),'--firmware-shim',str(out/'SILICIUM_UEFI.fd-bootshim'),
                 '--output',str(container)],stdout=log,stderr=subprocess.STDOUT)
    with (out/'packaging.log').open('w') as log:
        run([sys.executable,str(here/'prepare-external-image.py' if args.external_linux else here.parent/'profiling/prepare-timing-image.py'),
             *(['--container'] if args.stock else []),
             *(['--compact-payload'] if args.compact_payload else []),
             '--baseline',str(container),'--firmware-shim',str(out/'SILICIUM_UEFI.fd-bootshim'),
             '--output-dir',str(out/'candidate'),'--output-name',
             'pad2-v48-native-kpoc-gzip-avb.img' if args.stock_ufs else
             'pad2-v47-boot-mode-gzip-avb.img' if args.boot_mode_policy else
             'pad2-v46-usb-power-boot-gzip-avb.img' if args.usb_power_driver else
             'pad2-v45-usb-host-gzip-avb.img' if args.usb_host_assets else
             'pad2-v44-usb-menu-gzip-avb.img' if args.usb_menu else
             'pad2-v43-connected-shutdown-gzip-avb.img' if args.firmware_power_off else
             'pad2-v42-verified-transition-load-gzip-avb.img' if args.pmic_os_byte_load else
             'pad2-v41-os-memory-gzip-avb.img' if args.pmic_os_byte_probe else
             'pad2-v39-powered-firmware-gzip-avb.img' if args.vcs_firmware_start else
             'pad2-v38-vcs-hob-bounds-gzip-avb.img' if args.vcs_driver else
             'pad2-v35-firmware-load-gzip-avb.img' if args.firmware_load_probe else
             'pad2-v34-firmware-source-gzip-avb.img' if args.firmware_source_probe else
             'pad2-v33-firmware-preflight-gzip-avb.img' if args.firmware_preflight_dir else
             'pad2-v32-receive-lookup-gzip-avb.img' if channel_lookup_observed else
             'pad2-v31-fifo-diagnostic-gzip-avb.img' if channel_fifo_observed else
             'pad2-v30-channel-wait-gzip-avb.img' if channel_observed else
             'pad2-v29-shutdown-channel-gzip-avb.img' if args.shutdown_channel_driver else
             'pad2-v28-clean-display-gzip-avb.img' if args.clean_display else
             'pad2-v27-shutdown-notify-gzip-avb.img' if args.shutdown_notify_driver else
             'pad2-v26-power-actions-gzip-avb.img' if args.power_actions else
             'pad2-v25-main-disk-gzip-avb.img' if args.boot_disk_only else
             'pad2-v24-managed-menu-gzip-avb.img' if args.managed_entries else
             'pad2-v23-external-linux-gzip-avb.img' if args.external_linux else
             'pad2-v22-linux-files-gzip-avb.img' if args.linux_file_boot else
             'pad2-v21-efi-file-probe-gzip-avb.img' if args.file_probe_image else
             'pad2-v20-readonly-flush-gzip-avb.img' if args.readonly_flush_driver else
             'pad2-v17-standard-storage-gzip-avb.img' if args.standard else 'pad2-v15-storage-stop-gzip-avb.img',
             '--variant-note',
             'v10 plus restricted UFS and standard EDK2 DiskIo/Partition/FAT; read-only discovery stop' if args.standard else
             'v10 plus manually loaded restricted storage driver; read LBA1 only; stop before OS choice']+(['--firmware-bundle',str((args.firmware_preflight_dir/'firmware.bin').resolve())] if args.firmware_preflight_dir else []),
            stdout=log,stderr=subprocess.STDOUT)
    # Packaging helper is shared with timing images; replace its descriptive
    # defaults so this storage-only artifact cannot be mistaken for that test.
    manifest_path=out/'candidate/manifest.json'
    packaged=json.loads(manifest_path.read_text())
    packaged['status']='OFFLINE VERIFIED BUILD: hardware-unqualified storage stop-probe; not for installation'
    packaged['scope']=['manual restricted-driver LoadImage/StartImage after console',
                       'validate all physical BlockIo media read-only before reading',
                       'read LBA 1 only, one 4096-byte block per device',
                       'terminal stop; no OS selection or handoff']
    packaged['unchanged']=['all embedded OS payload bytes (not executed)',
                          'native appended DTB','AVB properties','v10 native gzip loading contract',
                          'automatic firmware driver set; restricted driver is embedded data']
    packaged['limits']=['not a timing test','no filesystem or persistence backend',
                        'combined candidate is hardware-unqualified',
                        'full physical reset required after probe; no same-session retry',
                        'native failure handling can still change slot state']
    if args.standard:
        packaged['scope']=['restricted driver manually started after console',
                           'validate mirrored GPT on all physical devices before connecting consumers',
                           'standard EDK2 drivers embedded as inert data; started only after GPT validation',
                           'open only ESP fallback path read-only; inspect 64-byte header, never execute',
                           'terminal stop, no OS handoff or variable updates']
        packaged['unchanged']=packaged['unchanged'][:-1]+['same pinned restricted UFS driver as hardware-passed v15 r2']
        packaged['limits'][1]='no persistent writes; file MZ header is not full EFI image validation'
    if args.readonly_flush_driver:
        packaged['variant']='v17 discovery with restricted read-only FlushBlocks no-op'
        packaged['unchanged'][-1]='restricted UFS driver differs only at FlushBlocks entry (8 bytes); all write-denial gates unchanged'
        packaged['scope'].append('FlushBlocks succeeds without device commands because no writes can be accepted')
    if args.file_probe_image:
        packaged['variant']='v21 read-only exact EFI file load/start/return qualification'
        packaged['scope']=['restricted read-only UFS and deferred standard storage drivers',
          'all physical GPTs validated before standard driver activation',
          'one expected ESP GUID; exact PROBE.EFI byte comparison',
          'standard device-path LoadImage with NULL source buffer; StartImage and return acknowledgement',
          'terminal stop; no OS handoff, variable updates or storage writes']
        packaged['childSHA256']=hashlib.sha256(child).hexdigest()
        packaged['childPath']='\\EFI\\PAD2\\PROBE.EFI'
    if args.linux_file_boot:
        packaged['status']='OFFLINE BUILD: hardware-unqualified Linux/Android menu; not for installation'
        packaged['unchanged']=['native appended DTB','AVB properties','native gzip loading contract','Android native handoff']
        packaged['variant']='v22 retained Android/Linux menu with standard ESP Linux file loading'
        packaged['scope']=['Android path unchanged; storage starts only for Linux selection',
          'qualified restricted read-only UFS and deferred standard filesystem drivers',
          'verify exact kernel, DTB, initrd and UTF-16 command files against qualified v10 reference bytes',
          'standard device-path LoadImage of ESP kernel; file-loaded DTB and LoadFile2 initrd',
          'Linux handoff; normal installed root; efi=noruntime; no firmware variable writes']
        packaged['limits']=['hardware-unqualified OS handoff with storage driver active',
          'reference payloads remain embedded only for qualification; no automatic fallback on missing/changed files',
          'not for installation; one RAM boot per fresh secure session; native failures can change slot state']
    if args.external_linux:
        packaged['variant']='v23 external Linux manifest; V3 container'
        packaged['scope'][2]='manifest-bounded file reads with SHA256 checks; no embedded Linux references'
        packaged['limits'][1]='missing or changed manifest/files stop; manifest provides integrity, not authenticity'
    if args.managed_entries:
        packaged['variant']='v24 read-only managed boot entries and generic EFI menu'
        packaged['scope'][0]='storage starts before menu; saved entries read-only; Android handoff unchanged'
        packaged['scope'].append('standard EFI_LOAD_OPTION snapshots, BootOrder/Timeout, generic EFI launch; BootNext refused')
    if args.boot_disk_only:
        packaged['variant']='v25 main-data-disk-only filesystem discovery'
        packaged['scope'].append('firmware LUN BlockIo interfaces removed before standard drivers; strict main disk GPT and GUID checks retained')
    if args.power_actions:
        packaged['variant']='v26 reboot and shutdown menu actions'
        packaged['scope'].append('explicit-only cold reboot and shutdown through existing PSCI ResetSystem; no fastboot action yet')
    if args.boot_mode_policy:
        packaged['variant']='v48 native allow_kpoc Shut down, unmodified platform UFSDxe' if args.stock_ufs else 'v47 v26 plus ABL boot-mode policy'
        packaged['scope'].append('oplusboot.mode other than normal/reboot (charger, rtc, crash) skips menu and storage, hands to native Android')
        packaged['scope'].append('Android-data rejection shown with check number and ABL mode')
        packaged['limits'].append('Charger-boot handoff hardware-unqualified; connected PMIC restart after shutdown is expected (PON log USB_CHARGER 0x71C2)')
    if args.shutdown_notify_driver:
        packaged['variant']='v27 delivery-checked shutdown notification RAM comparison'
        packaged['scope'].append('Shutdown requires exact matching charger acknowledgement and TX completion; bounded polling; failure stops for physical reset')
        packaged['limits'].append('Notification hypothesis only; stock Android also disables Type-C; connected power-off unqualified')
    if args.clean_display:
        packaged['variant']='v28 clean diagnostic display; shutdown transport unchanged'
        packaged['scope'].append('top-left text, cleared power-action screen, no raw trace overlays, bottom milestone indicator')
        packaged['limits'].append('Presentation not yet hardware-qualified')
    if args.shutdown_channel_driver:
        packaged['variant']='v29 terminal shutdown comparison with deferred LPASS-only GLink'
        packaged['scope'].append('GLink embedded inert; loaded only for explicit shutdown; exact LPASS edge; no QMP init; bounded PMIC open loops')
        packaged['limits'].append('No return to menu/OS after starting GLink; transport behavior and connected shutdown hardware-unqualified')
    if channel_observed:
        packaged['variant']='v30 native-width startup waits and channel failure attribution'
        packaged['scope'].append('32-bit counters preserve original 1000-poll waits; local SMEM readiness guard; exact native error report on failure')
        packaged['limits'].append('Longer intended wait is a possible fix, not a proven explanation of v29 failure')
    if channel_fifo_observed:
        packaged['variant']='v31 native FIFO polling and handshake snapshots'
        packaged['scope'].append('Observe actual inner FIFO return, core state, RX size and initial/latest shared indices; no peer index writes')
        packaged['limits'][-1]='Diagnostic only: v30 timeout did not resolve negotiation; snapshots are non-atomic and taken after native initialization'
    if channel_lookup_observed:
        packaged['variant']='v32 exact native receive-buffer lookup diagnostic'
        packaged['scope'].append('Single original receive lookup with preserved arguments/results; record EFI status, returned size and pointer presence')
    if args.firmware_preflight_dir:
        packaged['variant']='v33 read-only original-firmware RAM source and PMIC OS-state preflight'
        packaged['scope'].append('Explicit Shut down stops after verifying 60 RAM firmware files and reading native SDAM OS flag; no firmware start, PMIC write, GLink initialization or reset')
        packaged['limits'].append('Preflight only, not a shutdown fix or firmware loader qualification')
    if args.firmware_source_probe:
        packaged['variant']='v34 private RAM firmware source qualification; no firmware start'
        packaged['scope']=['Explicit Shut down selection: verify60 original RAM files and read PMIC OS byte; read native PIL configuration; check reserved destinations; install private read-only RAM filesystem and verify all60 files through it; terminal halt']
        packaged['limits']=['No firmware load/start, PAS call, PMIC write, GLink initialization, notification or reset on the preflight path', 'Native selector qualified only in modeled offline tests; actual PIL file consumer and firmware startup remain unqualified', 'RAM-only, not for installation; physical reset after result']
    if args.firmware_load_probe:
        packaged['variant']='v35 terminal native firmware start and charging connection test'
        packaged['scope']=['Qualified RAM source/config/memory checks; native dependency and resource checks; reject existing PIL contexts/remote RX buffer; require PMIC01, native SetOS0 and explicit readback00; native authenticated DTB then ADSP load from private RAM source; bounded charging connection check; terminal halt']
        packaged['limits']=['Changes PMIC OS byte and starts authenticated remote firmware; NOT read-only', 'No flash, slot change, firmware partition writes, shutdown notification, reset or OS return on test path', 'Absence of local context/RX buffer is a guard, not independent proof remote hardware is off; native PAS/proxy operations remain hardware-unqualified', 'Native loader/secure calls are not given a software timeout; physical reset may be needed', 'RAM-only, not for installation']
    if args.vcs_driver:
        packaged['variant']='v38 relocated handoff bounds and deferred two-rail VCS initialization'
        packaged['scope']=['Explicit Shut down only: prior firmware source/configuration guards, reject existing VCS protocol, DAL registry device or rail resources; check registry capacity; load private restricted VCS image; verify publication from that exact image and four rail/alias query handles; terminal halt']
        packaged['limits']=['Power-controller initialization is NOT read-only; no PMIC OS-mode change, firmware load, PAS, charging channel, notification or reset on this test path', 'Native constructors and power-controller calls may halt; physical reset required; no retry or OS return', 'Registry pointers are trusted native firmware state; bounded structural validation is not a general memory-corruption validator', 'RAM-only, hardware-unqualified, not for installation']
    if args.vcs_firmware_start:
        packaged['variant']='v39 restricted power initialization then controlled native firmware startup'
        packaged['scope']=['Explicit Shut down: source/configuration/reservation and absent-context checks; guarded private two-rail initialization; require all ADSP resources; native PMIC SetOS0 with readback; authenticated DTB then ADSP loading from private RAM filesystem; charging connection; terminal halt']
        packaged['limits']=['Changes power-controller state and PMIC OS mode; starts authenticated device firmware; NOT read-only', 'No flash, slot write, shutdown message, reset or OS return on test path', 'Native power/PIL/PAS calls may halt; physical reset required; no retry', 'RAM-only, hardware-unqualified combined path, not for installation']
    if args.pmic_os_byte_probe:
        packaged['variant']='v41 bounded static-image records and single PMIC OS-byte transition, terminal RAM probe'
        packaged['scope']=['Qualified power setup; resolve exact native SDAM target and normal SPMI route; reject dynamic remapping; require 01 through both reads; one direct write of00; require00 through both reads; terminal halt']
        packaged['limits']=['NOT read-only: changes power-controller state and one PMIC OS byte', 'No firmware start, flash, slot write, shutdown notification, reset or OS return on probe path', 'Native calls remain hardware-unqualified; physical reset required; not for installation']
    if args.pmic_os_byte_load:
        packaged['variant']='v42 verified narrow PMIC transition then guarded firmware loading'
        packaged['scope']=['Existing source/configuration/reservation/context/resource guards; qualified restricted power initialization; exact normal SPMI route; require01 through both reads; one00 write and both readbacks00; authenticated DTB then ADSP loading from private RAM source; charging connection; terminal halt']
        packaged['limits']=['NOT read-only: power initialization, one PMIC byte change and native firmware startup', 'No flash, slot write, shutdown notification, reset or OS return on selected test path', 'Combined path hardware-unqualified; native loader/secure calls may hang; physical reset required', 'RAM-only, not for installation']
    if args.firmware_power_off:
        packaged['variant']='v43 verified firmware startup then acknowledged shutdown'
        packaged['scope'].append('After successful connection only: one pinned shutdown notification; require matching acknowledgement and transmit completion; PSCI power-off; terminal stop on failure')
        packaged['limits']=['NOT read-only: power initialization, PMIC mode transition, firmware start, shutdown notification and power-off', 'No flash or slot write; hardware-unqualified connected shutdown behavior; not for installation', 'Native calls may hang; physical reset required after failure; no retries or OS return']
    if args.usb_menu:
        packaged['variant']='v44 USB fallback menu and explicit rescan; host startup not enabled'
        packaged['scope'].append('Explicit USB filesystem fallback scan/launch and rescan, maximum8 entries; no host driver activation')
    if args.usb_host_assets:
        packaged['variant']='v45 deferred USB host and fallback boot; tablet VBUS power pending'
        packaged['scope'].append('Explicit Start USB boot: preflight, source-built xHCI/USB bus/mass storage, original native PCI/config drivers, core0 hostmode1, recursive controlled connection, fallback scan/launch/return; original native exit cleanup retained')
        packaged['limits'].append('Hardware-unqualified native host startup and OS handoff; native initialization failure stops for physical reset; no USB auto-start on Android default')
        packaged['usbHostInputs']=json.loads((out/'storage-sources/Pad2UsbHostImages.json').read_text())
    if args.usb_power_driver:
        packaged['status']='OFFLINE BUILD: hardware-unqualified RAM USB boot candidate; not for installation'
        packaged['variant']='v46 complete RAM USB boot candidate: controlled power, native host and checked OS handoff'
        packaged['scope']=['Normal Android/Linux from ESP and saved entries; Android five-second default; USB is explicit only',
          'Qualified internal read-only storage precedes all USB startup; original Linux RAM reservations and Android handoff retained',
          'Hash-pinned original unit firmware in RAM; qualified guarded PMIC transition and authenticated DTB/ADSP loading',
          'Native charging subscription; require source-role permission, conservative 500mA limit and measured5V before USB enumeration',
          'Native hostcore0 plus exact standard xHCI/USB bus/mass storage; ordinary ARM64 fallback LoadImage/StartImage and rescan',
          'Source-role monitor can disable boost when withdrawn; no background power-on',
          'Before actual firmware exit: stop USB/role events, native core/IOMMU release, power-off, restore role, close channel, cancel owned proxy callbacks, checked PAS/proxy cleanup and dual-readback OS-mode restore; request a fresh memory map',
          'No firmware partition, slot, GPT or persistent-variable writes; no automatic USB start on the default boot path']
        packaged['limits']=['RAM-only; NOT for installation; combined tablet hardware path unqualified',
          'Native platform/secure calls may halt; partial failures stop for physical reset rather than launch an OS',
          'First USB source test uses an unpowered drive and500mA budget; native hardware/port compatibility and hot-rearm need physical qualification',
          'Returning EFI children may leave the USB session live; OS exit or explicit power action performs checked cleanup',
          'Generic USB block protocols are standard; the staged returning test application performs no writes',
          'Firmware is embedded for this RAM candidate; final daily-image startup cost and ESP firmware sourcing remain separate optimization']
        packaged['usbPowerInputs']=json.loads((out/'storage-sources/Pad2UsbPowerNativeOffsets.json').read_text())
    manifest_path.write_text(json.dumps(packaged,indent=2)+'\n')
    report={'status':'built offline; not hardware-qualified','workVolume':volume,
            'builder':BUILDER,'network':'none','baselineSHA256':BASELINE if args.baseline else None,'muVolume':args.mu_volume,'stockSHA256':hashlib.sha256(args.stock.read_bytes()).hexdigest() if args.stock else None,
            'candidate':json.loads((out/'candidate/manifest.json').read_text()),
            'restrictedDriverSHA256':hashlib.sha256(data).hexdigest(),
            'limits':('Hardware-unqualified combined USB power/boot/handoff candidate. No device commands.' if args.usb_power_driver else 'Hardware-unqualified Linux/Android handoff candidate. No device commands.' if args.linux_file_boot else 'Hardware-unqualified storage stop probe; no OS handoff. No device commands.')}
    (out/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report,indent=2))


if __name__=='__main__': main()

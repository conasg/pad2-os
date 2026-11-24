#!/usr/bin/env python3
"""VM-only standard ARM64 systemd-stub protocol and return-path integration.

The embedded child observes EFI protocols; it is not a Linux kernel. Uses
disposable read-only FAT images, real QEMU firmware and the existing production
ExitBootServices retry bridge with a VM resource-release callback.
"""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--headers', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--container', default='pad2-uki-tools-20261115')
    p.add_argument('--stub', type=Path)
    p.add_argument('--expected-stub-sha')
    p.add_argument('--fail-closed', action='store_true')
    a = p.parse_args()
    here = Path(__file__).resolve().parent
    repo = here.parents[4]
    out = a.output.resolve()
    relative = out.relative_to(repo)
    out.mkdir(parents=True, exist_ok=False)
    include = a.headers.resolve()
    compiler = ['clang', '--target=aarch64-pc-windows-msvc', '-ffreestanding', '-fshort-wchar',
                '-fno-stack-protector', '-fno-builtin', '-O2', '-Wall', '-Wextra', '-Werror',
                '-Wno-unused-function', '-Wno-unused-const-variable',
                '-I', str(include), '-I', str(include / 'AArch64'), '-I', str(out)]
    (out / 'fixture.dts').write_text('/dts-v1/; / { compatible = "pad2,uki-protocol-fixture"; model = "VM only, not Pad2 hardware"; };\n')
    subprocess.run(['dtc', '-I', 'dts', '-O', 'dtb', '-o', str(out / 'fixture.dtb'), str(out / 'fixture.dts')], check=True)
    dtb = (out / 'fixture.dtb').read_bytes()
    (out / 'Fixture.h').write_text('static const UINT8 ExpectedFdt[]={' + ','.join(map(str, dtb)) + '};\n')
    (out / 'initrd.bin').write_bytes(bytes(i ^ 0xa5 for i in range(64)))
    subprocess.run(compiler + ['-c', str(here / 'child.c'), '-o', str(out / 'child.obj')], check=True)
    runtime = here.parent / 'efi-probe/runtime.c'
    subprocess.run(compiler + ['-c', str(runtime), '-o', str(out / 'runtime.obj')], check=True)
    subprocess.run(['lld-link', '/entry:EfiMain', '/subsystem:efi_application', '/nodefaultlib',
                    '/machine:arm64', '/timestamp:0', '/version:1.0', '/out:' + str(out / 'CHILD.EFI'),
                    str(out / 'child.obj'), str(out / 'runtime.obj')], check=True)
    version = subprocess.check_output(['docker', 'exec', a.container, '/usr/lib/systemd/ukify', '--version'], text=True).strip()
    if version != 'ukify 257 (257.13-1~deb13u1)':
        raise ValueError('Unreviewed ukify version: ' + version)
    stub = '/usr/lib/systemd/boot/efi/linuxaa64.efi.stub'
    expected_sha = '2ca0d2b4e21d10dd67acf564e58570b6d36359e6d9e9aba43d50fc57996dcf94'
    if a.stub:
        if not a.expected_stub_sha:
            raise ValueError('Custom source-built stub requires its expected hash')
        expected_sha = a.expected_stub_sha
        if hashlib.sha256(a.stub.read_bytes()).hexdigest() != expected_sha:
            raise ValueError('Local stub hash mismatch')
        stub = '/work/' + a.stub.resolve().relative_to(repo).as_posix()
    stub_sha = subprocess.check_output(['docker', 'exec', a.container, 'sha256sum',
                                        stub], text=True).split()[0]
    if stub_sha != expected_sha:
        raise ValueError('Unreviewed standard stub')
    container_out = '/work/' + relative.as_posix()
    temp = '/tmp/pad2-uki-vm-' + hashlib.sha256(str(out).encode()).hexdigest()[:16] + '.efi'
    command = ['docker', 'exec', a.container, '/usr/lib/systemd/ukify', '--config=/dev/null', 'build',
               '--efi-arch=aa64', '--stub=' + stub,
               '--linux=' + container_out + '/CHILD.EFI', '--initrd=' + container_out + '/initrd.bin',
               '--devicetree=' + container_out + '/fixture.dtb', '--cmdline=pad2.vm=protocol-fixture quiet',
               '--os-release=ID=pad2vm\nNAME=Pad2 VM Protocol Fixture\n',
               '--uname=vm-protocol-fixture', '--output=' + temp]
    run = subprocess.run(command, text=True, capture_output=True)
    (out / 'ukify.log').write_text(run.stdout + run.stderr)
    run.check_returncode()
    subprocess.run(['docker', 'cp', a.container + ':' + temp, str(out / 'FIXTURE.EFI')], check=True)
    sp = importlib.util.spec_from_file_location('fat', here.parent / 'efi-probe/run-probe.py')
    fat = importlib.util.module_from_spec(sp)
    sp.loader.exec_module(fat)
    results = []
    for scenario, label in enumerate(('return', 'exit-retry', 'dt-install-failure', 'existing-initrd',
                                      'fixup-failure', 'fixup-success', 'fixup-resize')):
        d = out / label
        d.mkdir()
        subprocess.run(compiler + ['-DSCENARIO=' + str(scenario), '-DFAIL_CLOSED=' + str(int(a.fail_closed)),
                                   '-c', str(here / 'parent.c'), '-o', str(d / 'parent.obj')], check=True)
        subprocess.run(['lld-link', '/entry:EfiMain', '/subsystem:efi_application', '/nodefaultlib',
                        '/machine:arm64', '/timestamp:0', '/out:' + str(d / 'BOOTAA64.EFI'),
                        str(d / 'parent.obj'), str(out / 'runtime.obj')], check=True)
        disk, _ = fat.fat_disk({'EFI/BOOT/BOOTAA64.EFI': (d / 'BOOTAA64.EFI').read_bytes(),
                                'EFI/PAD2/FIXTURE.EFI': (out / 'FIXTURE.EFI').read_bytes()})
        (d / 'readonly.img').write_bytes(disk)
        shutil.copyfile('/opt/homebrew/share/qemu/edk2-arm-vars.fd', d / 'vars.fd')
        cmd = ['qemu-system-aarch64', '-machine', 'virt,accel=tcg', '-cpu', 'cortex-a72', '-m', '512',
               '-nographic', '-monitor', 'none', '-nic', 'none', '-semihosting-config', 'enable=on,target=native',
               '-drive', 'if=pflash,format=raw,readonly=on,file=/opt/homebrew/share/qemu/edk2-aarch64-code.fd',
               '-drive', 'if=pflash,format=raw,file=' + str(d / 'vars.fd'),
               '-drive', 'if=none,format=raw,readonly=on,file=' + str(d / 'readonly.img') + ',id=fixture',
               '-device', 'virtio-blk-device,drive=fixture']
        with (d / 'boot.log').open('wb') as log:
            run = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, timeout=60)
        log = (d / 'boot.log').read_text(errors='replace')
        marker = 'PAD2 UKI EXIT RETRY PASS' if scenario == 1 else 'PAD2 UKI VM SCENARIO PASS'
        assert run.returncode == 0 and marker in log and 'PAD2 UKI VM SCENARIO FAIL' not in log, log[-6000:]
        if scenario in (0, 1, 5, 6):
            assert 'PAD2 UKI CHILD DTB CMDLINE INITRD PASS' in log
        if scenario == 1:
            assert 'PAD2 UKI FIRST EXIT RETRY OBSERVED' in log and 'PAD2 UKI APPLICATION TPL CLEANUP PASS' in log
        if scenario in (2, 4):
            if a.fail_closed:
                assert 'PAD2 UKI DTB FAILURE BLOCKED CHILD' in log and 'PAD2 UKI CHILD REFUSED WRONG DEVICE TREE' not in log
            else:
                assert 'PAD2 UKI CHILD REFUSED WRONG DEVICE TREE' in log
        if scenario == 3:
            assert 'PAD2 UKI EXISTING INITRD REFUSED' in log and 'PAD2 UKI CHILD DTB CMDLINE INITRD PASS' not in log
        if scenario >= 4:
            assert 'PAD2 UKI FIXUP PROTOCOL PATH PASS' in log
        assert (d / 'readonly.img').read_bytes() == disk
        results.append({'scenario': label, 'status': 'PASS', 'media_unchanged': True})
        print(label + ': PASS', flush=True)
    report = {'status': 'PASS', 'builder': version, 'stub_sha256': stub_sha,
              'requires_fail_closed': a.fail_closed,
              'fixture_sha256': hashlib.sha256((out / 'FIXTURE.EFI').read_bytes()).hexdigest(),
              'source_sha256': {str(path.relative_to(repo)): hashlib.sha256(path.read_bytes()).hexdigest()
                                for path in (here / 'Contract.h', here / 'child.c', here / 'parent.c', Path(__file__).resolve(),
                                             here.parent.parent / 'usb/Pad2UsbHandoff.h', runtime)},
              'cases': results, 'scope': __doc__,
              'limits': 'EFI observing child is not Linux; no Pad2 hardware, native USB/DSP cleanup, signatures, actual Linux EFI-stub retry, or tablet DTB qualification'}
    (out / 'result.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()

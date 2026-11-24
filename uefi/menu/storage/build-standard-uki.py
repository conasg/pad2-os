#!/usr/bin/env python3
"""Build an OFFLINE UKI using standard ukify; never mounts or writes an ESP.

Requires the retained PD2LNX01 manifest so inputs cannot silently diverge from
the selected working payload set. Output must be a new local directory.
"""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess


def module(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name + '.py'))
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ('files', 'manifest', 'stub', 'os-release', 'output-dir'):
        p.add_argument('--' + name, type=Path, required=True)
    p.add_argument('--kernel-release', required=True)
    p.add_argument('--ukify', default='/usr/lib/systemd/ukify')
    a = p.parse_args()
    if not a.kernel_release or any(c.isspace() or ord(c) < 32 for c in a.kernel_release):
        raise ValueError('Invalid kernel release')
    # Snapshot all inputs before invoking an external builder. Verify the copy,
    # not only paths that another process could change while ukify reads them.
    a.output_dir.mkdir(parents=True, exist_ok=False)
    stage = a.output_dir / 'inputs'
    stage.mkdir()
    manifest_tool = module('prepare-linux-manifest')
    for name, (low, high) in zip(manifest_tool.NAMES, manifest_tool.LIMITS):
        source = a.files / name
        if source.is_symlink() or not source.is_file() or not low <= source.stat().st_size <= high:
            raise ValueError('Invalid source: ' + name)
        shutil.copyfile(source, stage / name)
    manifest, payload_report = manifest_tool.encode(stage)
    if manifest != a.manifest.read_bytes():
        raise ValueError('Payloads differ from selected manifest')
    kernel = (stage / 'Image.efi').read_bytes()
    if ('Linux version ' + a.kernel_release + ' ').encode() not in kernel:
        raise ValueError('Kernel release not found in selected kernel')
    cmdline = (stage / 'cmdline.utf16').read_bytes().decode('utf-16le')[:-1]
    (stage / 'cmdline.utf8').write_bytes(cmdline.encode('utf-8'))
    osrel = a.os_release.read_bytes()
    if b'\0' in osrel or b'ID=' not in osrel:
        raise ValueError('Invalid OS release description')
    (stage / 'os-release').write_bytes(osrel)
    shutil.copyfile(a.stub, stage / 'linuxaa64.efi.stub')
    image = a.output_dir / 'PAD2-UKI-OFFLINE.efi'
    command = [a.ukify, '--config=/dev/null', 'build', '--efi-arch=aa64',
               '--stub=' + str(stage / 'linuxaa64.efi.stub'), '--linux=' + str(stage / 'Image.efi'),
               '--initrd=' + str(stage / 'initrd.gz'), '--devicetree=' + str(stage / 'pad2.dtb'),
               '--cmdline=@' + str(stage / 'cmdline.utf8'), '--os-release=@' + str(stage / 'os-release'),
               '--uname=' + a.kernel_release, '--output=' + str(image)]
    run = subprocess.run(command, text=True, capture_output=True)
    (a.output_dir / 'ukify-build.log').write_text(run.stdout + run.stderr)
    run.check_returncode()
    expected = {'.linux': kernel, '.initrd': (stage / 'initrd.gz').read_bytes(),
                '.dtb': (stage / 'pad2.dtb').read_bytes(), '.cmdline': cmdline.encode(),
                '.osrel': osrel, '.uname': a.kernel_release.encode()}
    result = module('verify-uki').verify(image.read_bytes(), expected)
    result.update({'image_sha256': hashlib.sha256(image.read_bytes()).hexdigest(),
                   'image_bytes': image.stat().st_size, 'payloads': payload_report,
                   'stub_sha256': hashlib.sha256((stage / 'linuxaa64.efi.stub').read_bytes()).hexdigest(),
                   'builder_version': subprocess.check_output([a.ukify, '--version'], text=True).strip(),
                   'command': command, 'qualification': 'OFFLINE ONLY; not staged on ESP or boot-tested'})
    (a.output_dir / 'verification.json').write_text(json.dumps(result, indent=2) + '\n')
    print('PASS: standard ARM64 UKI built and independently checked; hardware boot unqualified')


if __name__ == '__main__':
    main()

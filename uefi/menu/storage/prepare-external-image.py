#!/usr/bin/env python3
"""Package V3 external Linux, optionally compacting the native payload."""
import argparse
import gzip
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def compact_payload(image, fields, firmware_end):
    payload = 0x800000
    android_offset, size, fdt_offset, capacity = fields[10:]
    source = payload + android_offset
    saved = payload + fdt_offset
    if not (64 <= size and source + size <= saved and
            0 < capacity <= 0x200000 and saved + capacity <= len(image)):
        raise ValueError('invalid Android or saved FDT extent')
    text_offset, runtime_span, flags = struct.unpack_from('<3Q', image, source + 8)
    if (image[source+56:source+60] != b'ARM\x64' or text_offset or flags & 1 or
            not size <= runtime_span <= 0x4000000):
        raise ValueError('unsupported native Android Image header')

    # At the lowest SEC container base (the BDS copy target, 0xa8000000),
    # the Android source must clear the entire native runtime destination.
    # It must also stay above any firmware bundle placed in the cleared Linux extent.
    start = max((runtime_span + 4095) & ~4095, (firmware_end + 4095) & ~4095)
    if start > source:
        raise ValueError('compact Android placement conflicts with the existing payload')
    workspace = (start + size + 7) & ~7
    compact = image[:start] + image[source:source+size]
    compact.extend(bytes(workspace - len(compact)))
    compact.extend(image[saved:saved+capacity])
    fields[1] = len(compact) - payload
    fields[10] = start - payload
    fields[12] = workspace - payload
    struct.pack_into('<8s13Q', compact, payload, *fields)
    struct.pack_into('<Q', compact, 16, len(compact))
    return compact


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--baseline', type=Path, required=True)
    p.add_argument('--firmware-shim', type=Path, required=True)
    p.add_argument('--output-dir', type=Path, required=True)
    p.add_argument('--output-name', default='pad2-v23-external-linux-gzip-avb.img')
    p.add_argument('--variant-note', default='V3 external Linux with manifest verification')
    p.add_argument('--firmware-bundle',type=Path)
    p.add_argument('--container', action='store_true', help='--baseline is a storage/make-container.py image, not v10')
    p.add_argument('--compact-payload', action='store_true', help='move Android and the saved FDT workspace to the variant A offsets')
    args = p.parse_args(argv)
    if Path(args.output_name).name != args.output_name or not args.output_name.endswith('.img'):
        p.error('output name must be one .img filename')
    if args.output_dir.exists():
        p.error('output directory exists; refusing to replace evidence')
    menu = Path(__file__).resolve().parent.parent
    spec = importlib.util.spec_from_file_location('raw_reference', menu / 'tools/prepare-raw-comparison.py')
    reference = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(reference)
    baseline = args.baseline.resolve()
    original = baseline.read_bytes()
    raw, dtb = reference.extract(original, container=args.container)
    shim = args.firmware_shim.read_bytes()
    if not 0x400000 < len(shim) < 0x800000 or shim[56:60] != b'ARM\x64':
        p.error('unexpected rebuilt shim size or ARM64 header')
    if shim[8:16] != raw[8:16] or shim[24:64] != raw[24:64]:
        p.error('timing comparison must preserve the baseline header contract')
    changed = bytearray(shim + bytes(0x800000 - len(shim)) + raw[0x800000:])
    changed[16:24] = raw[16:24]
    if len(changed) != len(raw) or changed[0x800000:] != raw[0x800000:]:
        raise RuntimeError('OS payload/container span changed')
    fields = list(struct.unpack_from('<8s13Q', raw, 0x800000))
    if fields[0] != b'PAD2EFI2':
        raise RuntimeError('expected legacy payload')
    # Only the four Linux extents and their descriptors change. Keep all gaps,
    # Android, saved FDT workspace, total span and native appended DTB identical.
    removed=[]
    for index in range(2,10,2):
        offset,size=fields[index:index+2]
        start=0x800000+offset; end=start+size
        if offset<112 or size==0 or end>len(raw):
            raise RuntimeError('invalid reference extent')
        removed.append({'offset':offset,'bytes':size,'sha256':hashlib.sha256(raw[start:end]).hexdigest()})
        changed[start:end]=bytes(size)
        fields[index:index+2]=[0,0]
    fields[0]=b'PAD2EFI3'
    struct.pack_into('<8s13Q',changed,0x800000,*fields)
    firmware_source=None
    if args.firmware_bundle:
        bundle=args.firmware_bundle.read_bytes()
        if len(bundle)==0 or len(bundle)>0x4000000:
            raise RuntimeError('firmware bundle bounds')
        start=0x800000+0x200000
        if removed[0]['offset']!=0x200000 or len(bundle)>removed[0]['bytes'] or any(changed[start:start+len(bundle)]):
            raise RuntimeError('firmware source must fit cleared Linux extent')
        changed[start:start+len(bundle)]=bundle
        firmware_source={'offset':0x200000,'bytes':len(bundle),'sha256':hashlib.sha256(bundle).hexdigest()}
    android_start=0x800000+fields[10]
    if changed[android_start:]!=raw[android_start:] or len(changed)!=len(raw):
        raise RuntimeError('Android/FDT workspace or native span changed')
    if args.compact_payload:
        firmware_end = (start + len(bundle) if firmware_source else
                        0x800000 + struct.calcsize('<8s13Q'))
        changed = compact_payload(changed, fields, firmware_end)
    compressed = gzip.compress(changed, compresslevel=6, mtime=0)
    compressed = compressed[:9] + b'\xff' + compressed[10:]
    kernel = compressed + dtb
    header = bytearray(original[:4096])
    struct.pack_into('<I', header, 8, len(kernel))
    wrapper = bytes(header) + kernel + bytes(reference.ALIGN(len(kernel)) - len(kernel)) + bytes(4096)
    args.output_dir.mkdir(parents=True)
    output = args.output_dir / args.output_name
    with tempfile.TemporaryDirectory(dir=args.output_dir) as temp:
        source = Path(temp) / 'boot.img'
        source.write_bytes(wrapper)
        result = subprocess.run([sys.executable, str(menu / 'package-install.py'),
                                 '--input', str(source), '--reference', str(baseline),
                                 '--output', str(output)], check=True, text=True, capture_output=True)
    packed = output.read_bytes()
    if packed[:len(wrapper)] != wrapper or gzip.decompress(compressed) != changed:
        raise RuntimeError('packaging round-trip mismatch')
    sha = lambda data: hashlib.sha256(data).hexdigest()
    report = {
        'status': 'OFFLINE ONLY: external Linux; hardware-unqualified; not for installation',
        'variant': args.variant_note,
        'firmwareSource':firmware_source,
        'imageSHA256': sha(packed), 'baselineSHA256': sha(original),
        'firmwareShimSHA256': sha(shim), 'decodedSHA256': sha(changed),
        'newPayloadAreaSHA256': sha(changed[0x800000:]), 'nativeDtbSHA256': sha(dtb),
        'imageBytes': len(packed), 'kernelBytes': len(kernel), 'decodedSpan': len(changed),
        'nativeLoading': 'baseline gzip path; raw-offset comparison is a separate image',
        'scope': ['Linux files loaded from ESP and checked against LINUX.BIN',
                  'embedded Linux extents zeroed and descriptors removed'],
        'removedLinuxExtents': removed,
        'androidSHA256': sha(raw[android_start:android_start+fields[11]]),
        'unchanged': ['Android bytes and offset', 'saved native FDT workspace',
                      'native appended DTB', 'decoded span', 'native gzip loading contract'],
        'limits': ['hardware-unqualified', 'manifest is integrity checking, not authentication',
                   'no persistence or runtime variable changes', 'not for installation'],
    }
    if args.compact_payload:
        report['unchanged'] = ['Android bytes', 'saved native FDT workspace contents',
                               'native appended DTB', 'native gzip loading contract']
        report['compactPayload'] = {'totalSize': fields[1], 'androidOffset': fields[10],
                                    'savedFdtOffset': fields[12]}
    (args.output_dir / 'manifest.json').write_text(json.dumps(report, indent=2) + '\n')
    (args.output_dir / 'avb-packaging.txt').write_text(result.stdout)
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()

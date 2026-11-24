#!/usr/bin/env python3
"""Read the current Android boot context without root, reboot or device writes.

Run immediately after the transition of interest, before any additional reset.
This cannot observe charging boots where Android ADB never becomes available.
It does not infer original ABL context from a separately booted Linux cmdline.
"""
import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import shutil
import subprocess

KEYS = (
    'oplusboot.mode', 'androidboot.mode', 'androidboot.force_normal_boot',
    'androidboot.bootreason', 'androidboot.boot_reason', 'androidboot.reason',
    'androidboot.slot_suffix',
)
PROPS = (
    'ro.bootmode', 'ro.boot.mode', 'ro.boot.bootreason', 'ro.boot.boot_reason',
    'ro.boot.reason', 'ro.boot.force_normal_boot', 'ro.boot.slot_suffix',
    'sys.boot.reason', 'sys.boot_completed', 'ro.boot.oplusboot.mode',
)
SOURCES = {
    'cmdline': '/proc/cmdline',
    'bootconfig': '/proc/bootconfig',
    'deviceTreeBootargs': '/sys/firmware/devicetree/base/chosen/bootargs',
}


def selected_fields(text):
    """Preserve duplicate observations, including contradictory mode values."""
    fields = []
    keys = '|'.join(re.escape(key) for key in KEYS)
    pattern = rf'(?:^|[\s;\x00])({keys})\s*=\s*(?:"([^"\r\n]*)"|([^\s;\x00"]+))'
    for match in re.finditer(pattern, text):
        fields.append({'key': match[1], 'value': match[2] if match[2] is not None else match[3]})
    return fields


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--serial', default='73cc8f14')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.output.exists():
        parser.error('output exists; refusing to overwrite evidence')
    adb = shutil.which('adb')
    if not adb:
        parser.error('adb unavailable')

    def call(command):
        try:
            result = subprocess.run([adb, '-s', args.serial, *command],
                                    capture_output=True, timeout=10)
            return {'status': result.returncode,
                    'text': result.stdout.decode('utf-8', errors='replace')}
        except subprocess.TimeoutExpired:
            return {'status': 'timeout', 'text': ''}

    state = call(['get-state'])
    if state['status'] != 0 or state['text'].strip() != 'device':
        parser.error('Android ADB unavailable; no reboot or recovery action attempted')

    def identity():
        result = call(['shell', 'cat', '/proc/sys/kernel/random/boot_id'])
        return {'status': result['status'], 'value': result['text'].strip()}

    before = identity()
    properties = {}
    for prop in PROPS:
        result = call(['shell', 'getprop', prop])
        properties[prop] = {'status': result['status'], 'value': result['text'].strip()}
    sources = {}
    for name, path in SOURCES.items():
        # Fixed paths, bounded device read. Do not store unrelated cmdline IDs.
        result = call(['exec-out', 'head', '-c', '65537', path])
        text = result['text']
        oversize = len(text.encode('utf-8')) > 65536
        sources[name] = {'path': path, 'status': result['status'],
                         'oversize': oversize,
                         'fields': selected_fields(text) if result['status'] == 0 and not oversize else [],
                         'available': result['status'] == 0 and not oversize and bool(text)}
    after = identity()
    stable = (before['status'] == after['status'] == 0 and
              bool(before['value']) and before['value'] == after['value'])
    report = {
        'status': 'SAME-BOOT READ-ONLY CAPTURE' if stable else 'BOOT IDENTITY UNPROVEN',
        'timeUTC': datetime.now(timezone.utc).isoformat(),
        'serial': args.serial, 'bootIdentityBefore': before, 'bootIdentityAfter': after,
        'sameBootIdentityVerified': stable, 'properties': properties, 'sources': sources,
        'deviceWrites': False, 'rootRequested': False, 'rebootRequested': False,
        'limits': [
            'Caller must establish this is the first boot after the tested shutdown.',
            'No same-boot claim if identity could not be read or changed during capture.',
            'Unavailable or missing fields do not establish normal mode.',
            'Properties and kernel inputs may differ; preserve conflicts instead of choosing a winner.',
            'No PON or physical rail measurement; these fields alone do not prove power-off vs reset.',
            'Charging mode without working ADB cannot be observed by this helper.',
        ],
    }
    args.output.mkdir(parents=True)
    (args.output / 'boot-context.json').write_text(json.dumps(report, indent=2) + '\n')
    print(report['status'])
    for name, source in sources.items():
        print(name, source['fields'] if source['available'] else 'unavailable')


if __name__ == '__main__':
    main()

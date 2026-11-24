#!/usr/bin/env python3
"""Rebuild/run CPU-only cleanup checks. No tablet, network or device commands.

Native ARM replay reports are separate retained evidence; this runner does not
mislabel them as fresh executions. Firmware integration remains disabled.
"""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output-directory', type=Path, required=True)
    p.add_argument('--clang', default='/opt/homebrew/opt/llvm/bin/clang')
    a = p.parse_args()
    here = Path(__file__).resolve().parent
    root = here.parents[2]
    binary = root/'uefi/Binaries-eea/QcomPkg/Drivers/SPMIDxe/SPMIDxe.efi'
    blob = binary.read_bytes()
    sha = lambda data: hashlib.sha256(data).hexdigest()
    assert sha(blob) == '4ced0343d77e2ba80369bed1df24a0bbae6ab36ccca1539dd7ba46f9234e94bf'
    # Verify generated code arrays against the actual pinned image before tests.
    pins = (here/'Pad2SpmiCodePins.h').read_text()
    checked = []
    for offset, body in re.findall(r'Pad2SpmiCode([0-9a-f]+)\[\]=\{([^}]+)\}', pins):
        data = bytes(int(x, 16) for x in body.split(','))
        start = int(offset, 16)
        assert data == blob[start:start+len(data)]
        checked.append({'offset': start, 'bytes': len(data), 'sha256': sha(data)})
    assert [x['offset'] for x in checked] == [0x2d3c, 0x3578, 0x3a7c, 0x2ed4]
    a.output_directory.mkdir(mode=0o700, parents=False, exist_ok=False)
    out = a.output_directory.resolve()
    compiler = shutil.which(a.clang)
    if not compiler:
        raise RuntimeError('specified clang compiler was not found')
    commands = []
    for name in ('shutdown-irq', 'spmi-ownership', 'shutdown-irq-binding', 'spmi-snapshot'):
        source = here/f'test-{name}.c'
        executable = out/f'test-{name}'
        commands.append((f'compile-{name}', [compiler, '-std=c11', '-Wall', '-Wextra', '-Werror',
                         '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-g', str(source), '-o', str(executable)]))
        commands.append((name, [str(executable)]+([str(binary)] if name == 'spmi-snapshot' else [])))
    commands.append(('recovery-repair', [sys.executable, str(here/'test-recovery-repair.py')]))
    results = []
    for name, command in commands:
        run = subprocess.run(command, text=True, capture_output=True)
        (out/f'{name}.txt').write_text(run.stdout+run.stderr)
        results.append({'name': name, 'command': command, 'returncode': run.returncode,
                        'log': f'{name}.txt'})
        if run.returncode:
            break
    sources = list(here.glob('Pad2*Irq*.h'))+[here/'Pad2SpmiOwnership.h', here/'Pad2SpmiSnapshot.h',
              here/'Pad2SpmiCodePins.h', here/'Pad2ShutdownTypes.h', here/'prepare-recovery-repair.py', here/'test-recovery-repair.py',
              Path(__file__).resolve()]+[here/f'test-{n}.c' for n in
              ('shutdown-irq', 'spmi-ownership', 'shutdown-irq-binding', 'spmi-snapshot')]
    report = {'status': 'PASS' if len(results) == len(commands) and all(x['returncode'] == 0 for x in results) else 'FAIL',
              'scope': 'Fresh offline component rebuilds and tests; not hardware qualification',
              'tablet_access': False, 'firmware_linked_or_enabled': False, 'repair_applied': False,
              'native_image_sha256': sha(blob), 'checked_code_pins': checked,
              'sources': {str(s.relative_to(root)): sha(s.read_bytes()) for s in sorted(set(sources))},
              'checks': results,
              'remaining': ['EDK2 platform Environment/ReadChecked adapter and image lifetime/TPL validation',
                            'Owned controller pending-register snapshot and acknowledgement policy',
                            'Actual enable/latch and PON event evidence before activating cleanup',
                            'Separately checked application of the prepared recovery repair']}
    (out/'qualification.json').write_text(json.dumps(report, indent=2)+'\n')
    print(report['status']+': offline cleanup composition; tablet untouched')
    return 0 if report['status'] == 'PASS' else 1


if __name__ == '__main__':
    raise SystemExit(main())

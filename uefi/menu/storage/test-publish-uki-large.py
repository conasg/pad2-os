#!/usr/bin/env python3
"""Large real Linux UKI publication/retry, still on an offline Linux sandbox."""
import argparse
import errno
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess


def module(path):
    s = importlib.util.spec_from_file_location(path.stem.replace('-', '_'), path)
    m = importlib.util.module_from_spec(s)
    s.loader.exec_module(m)
    return m


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--bundle', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    a.output.mkdir(parents=True, exist_ok=False)
    here = Path(__file__).resolve().parent
    pub, entries = module(here / 'publish-uki-offline.py'), module(here / 'managed-entries.py')
    report = json.loads((a.bundle / 'verification.json').read_text())
    image, sha = a.bundle / 'PAD2-UKI-OFFLINE.efi', report['image_sha256']
    release = next(x.split('=', 1)[1] for x in report['command'] if x.startswith('--uname='))
    assert image.stat().st_size == report['image_bytes'] and image.stat().st_size > 2 * 1024 * 1024
    writer = a.output / 'writer'
    subprocess.run(['clang', '-fsanitize=address,undefined', '-g', str(here / 'boot-store-tool.c'), '-o', str(writer)], check=True)
    identity = {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}
    initial = entries.encode({'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'},
                                                      {'number': 1, 'label': 'Previous Linux', 'kind': 'linux'}]}, 21)

    def root(label):
        r = a.output / label
        (r / 'EFI/Linux').mkdir(parents=True)
        (r / 'EFI/PAD2').mkdir()
        (r / '.pad2-offline-esp.json').write_text(json.dumps({'format': 'PAD2-OFFLINE-ESP-1', 'identity': identity}))
        (r / '.pad2-update.lock').touch()
        (r / 'EFI/PAD2/BOOT0.BIN').write_bytes(initial)
        (r / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536))
        return r

    def run(r, checkpoint=lambda name: None):
        return pub.publish(r, image, sha, 'caihong', release, 'Linux ' + release, identity, writer, checkpoint)

    first = root('normal')
    events = []
    one = run(first, events.append)
    assert events.count('copy_chunk') > 2 and one['registry']['generation'] == 22 and one['registry']['order'] == [0, 1, 2]
    assert (first / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial
    repeated = run(first)
    assert repeated['registry']['already_present'] and repeated['registry']['generation'] == 22
    second = root('mid-copy-interruption')
    chunks = 0

    def interrupt(event):
        nonlocal chunks
        if event == 'copy_chunk':
            chunks += 1
            if chunks == 3:
                raise OSError(errno.EIO, 'injected after three real image chunks')

    try:
        run(second, interrupt)
    except OSError:
        pass
    else:
        raise AssertionError('Did not interrupt multi-chunk copy')
    assert not any((second / 'EFI/PAD2/BOOT1.BIN').read_bytes())
    assert (second / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial and not list((second / 'EFI/Linux').iterdir())
    retried = run(second)
    assert retried['registry']['generation'] == 22 and retried['registry']['order'] == [0, 1, 2]
    assert hashlib.sha256(image.read_bytes()).hexdigest() == sha
    result = {'status': 'PASS', 'image_bytes': report['image_bytes'], 'image_sha256': sha,
              'copy_chunks': events.count('copy_chunk'), 'registry_after_publish': one['registry'],
              'idempotent_retry': repeated['registry'], 'interrupted_then_retried': retried['registry'],
              'original_input_unchanged': True, 'scope': __doc__,
              'limits': 'No execution of Linux, no ESP mount or physical storage durability proof; old Linux is a registry fixture'}
    (a.output / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    print('PASS: real Linux UKI publication, idempotent retry, three-chunk interruption and successful retry', flush=True)


if __name__ == '__main__':
    main()

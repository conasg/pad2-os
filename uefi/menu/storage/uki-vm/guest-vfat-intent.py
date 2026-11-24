#!/usr/bin/env python3
"""VM-only structured stage intent with actual VFAT and a RAM journal.

    No persistent root-journal or physical durability qualification.
"""
import errno
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess


def module(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), '/app/' + name + '.py')
    result = importlib.util.module_from_spec(spec); spec.loader.exec_module(result); return result


def main():
    assert os.uname().release == '7.3.0-camerapm'
    assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0') == b'linux,dummy-virt'
    assert Path('/sys/block/vda/serial').read_text().strip() == 'PAD2_VFAT_ONLY'
    journal_root = Path('/run/pad2-journals'); journal_root.mkdir(mode=0o700); journal_root.chmod(0o700)
    subprocess.run(['mount', '-t', 'tmpfs', '-o', 'mode=0700', 'tmpfs', str(journal_root)], check=True)
    pub, protocol, jm, entries = [module(name) for name in ['publish-uki-offline', 'publish-intent', 'update-journal', 'managed-entries']]
    item = json.loads(Path('/app/inputs.json').read_text())['fixture']
    identity = {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}
    initial = entries.encode({'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'}, {'number': 1, 'label': 'Previous Linux', 'kind': 'linux'}]}, 31)
    states = []; results = []

    def setup(label):
        root = Path('/esp') / ('intent-' + label); (root / 'EFI/Linux').mkdir(parents=True); (root / 'EFI/PAD2').mkdir()
        (root / '.pad2-offline-esp.json').write_text(json.dumps({'format': 'PAD2-OFFLINE-ESP-1', 'identity': identity})); (root / '.pad2-update.lock').touch()
        (root / 'EFI/PAD2/BOOT0.BIN').write_bytes(initial); (root / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536)); (root / 'EFI/Linux/OLD.BIN').write_bytes(b'accepted payload sentinel')
        transaction = hashlib.sha256(label.encode()).hexdigest()[:32]; path = journal_root / label; path.mkdir(mode=0o700); path.chmod(0o700)
        journal = jm.Journal(path, transaction, path.stat().st_dev, root.stat().st_dev, create=True)
        tail = journal.append('intent', {'image_sha256': item['sha256'], 'scope': 'VM RAM record only'}, 0, jm.ZERO)['record']['checksum']
        return root, journal, transaction, tail

    def inspect(root):
        return json.loads(subprocess.check_output(['/app/writer', '--inspect', str(root / 'EFI/PAD2/BOOT0.BIN'), str(root / 'EFI/PAD2/BOOT1.BIN')], text=True))

    def publish(root, transaction, intent, checkpoint=lambda _: None):
        return pub.publish(root, '/app/' + item['file'], item['sha256'], 'caihong', item['release'], 'Intent Linux', identity, '/app/writer', checkpoint, intent=intent, transaction=transaction)

    def ack(root, journal, tail, request):
        assert not (root / 'EFI/Linux' / request['stage']).exists()
        answer = protocol.acknowledge(request, journal.append('stage_create_intent', request, 1, tail))
        assert not (root / 'EFI/Linux' / request['stage']).exists(); return answer

    def passed(name, root, generation):
        assert (root / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial and (root / 'EFI/Linux/OLD.BIN').read_bytes() == b'accepted payload sentinel'
        assert inspect(root)['generation'] == generation and inspect(root)['order'][:2] == [0, 1]
        states.append((root, generation)); results.append(name); print('PAD2 VFAT INTENT CASE ' + name, flush=True)

    root, journal, transaction, tail = setup('normal'); observed = []
    def good(request): observed.append(json.loads(json.dumps(request))); return ack(root, journal, tail, request)
    assert publish(root, transaction, good)['registry']['generation'] == 32
    assert len(journal.inspect()['records']) == 2 and not list((root / 'EFI/Linux').glob('.pad2-stage-*'))
    assert publish(root, transaction, lambda _: (_ for _ in ()).throw(AssertionError('Unexpected new staging')))['registry']['already_present']
    assert hashlib.sha256((root / 'EFI/Linux' / observed[0]['target']).read_bytes()).hexdigest() == item['sha256']; journal.close(); passed('acknowledged creation, pinned-inode rename and idempotent retry', root, 32)

    root, journal, transaction, tail = setup('denied')
    try: publish(root, transaction, lambda _: None)
    except ValueError: pass
    else: raise AssertionError('Missing ack accepted')
    assert not list((root / 'EFI/Linux').glob('.pad2-stage-*')) and not list((root / 'EFI/Linux').glob('*.efi')); journal.close(); passed('missing acknowledgement prevents any VFAT stage', root, 31)

    root, journal, transaction, tail = setup('collision'); paths = []
    def collision(request):
        answer = ack(root, journal, tail, request); path = root / 'EFI/Linux' / request['stage']; path.write_bytes(b'foreign collision'); paths.append(path); return answer
    try: publish(root, transaction, collision)
    except FileExistsError: pass
    else: raise AssertionError('Stage collision accepted')
    assert paths[0].read_bytes() == b'foreign collision'; journal.close(); passed('failed exclusive creation preserves foreign VFAT stage', root, 31)

    root, journal, transaction, tail = setup('replacement'); requests = []
    def record(request): requests.append(request['stage']); return ack(root, journal, tail, request)
    def replace(event):
        if event == 'before_publish':
            path = root / 'EFI/Linux' / requests[0]; path.rename(path.with_name('MOVED.BIN')); path.write_bytes(b'foreign replacement')
    try: publish(root, transaction, record, replace)
    except ValueError: pass
    else: raise AssertionError('Replaced VFAT stage accepted')
    assert (root / 'EFI/Linux' / requests[0]).read_bytes() == b'foreign replacement' and not list((root / 'EFI/Linux').glob('*.efi')); journal.close(); passed('pinned VFAT inode detects replacement without deleting it', root, 31)

    root, journal, transaction, tail = setup('committed-error'); requests = []
    def record(request): requests.append(dict(request)); return ack(root, journal, tail, request)
    def after_commit(event):
        if event == 'registry_committed': raise OSError(errno.EIO, 'controlled post-commit error')
    try: publish(root, transaction, record, after_commit)
    except OSError as error: assert error.errno == errno.EIO
    else: raise AssertionError('Post-commit error not reached')
    assert journal.inspect()['records'][-1]['event'] == 'stage_create_intent'
    assert hashlib.sha256((root / 'EFI/Linux' / requests[0]['target']).read_bytes()).hexdigest() == item['sha256']; journal.close(); passed('registry commitment survives later error and earlier journal phase', root, 32)

    root, journal, transaction, tail = setup('destination-race'); targets = []
    def record(request): targets.append(request['target']); return ack(root, journal, tail, request)
    def race(event):
        if event == 'before_publish': (root / 'EFI/Linux' / targets[0]).write_bytes(b'foreign immutable destination')
    try: publish(root, transaction, record, race)
    except FileExistsError: pass
    else: raise AssertionError('Destination race overwritten')
    assert (root / 'EFI/Linux' / targets[0]).read_bytes() == b'foreign immutable destination' and not list((root / 'EFI/Linux').glob('.pad2-stage-*')); journal.close(); passed('no-replace collision cleans only owned open VFAT stage', root, 31)

    os.sync(); subprocess.run(['umount', '/esp'], check=True)
    check = subprocess.run(['/usr/sbin/fsck.fat', '-n', '/dev/vda'], capture_output=True, text=True); print(check.stdout + check.stderr, flush=True); assert check.returncode == 0
    subprocess.run(['mount', '-t', 'vfat', '-o', 'ro', '/dev/vda', '/esp'], check=True)
    for root, generation in states: assert inspect(root)['generation'] == generation
    subprocess.run(['umount', '/esp'], check=True); subprocess.run(['umount', str(journal_root)], check=True)
    results.append('clean filesystem check and readonly remount preserve every registry generation')
    print('PAD2_VFAT_INTENT_RESULT ' + json.dumps({'status': 'PASS', 'cases': results, 'scope': __doc__}, separators=(',', ':')), flush=True)
    print('PAD2 VFAT INTENT VM PASS', flush=True)


if __name__ == '__main__': main()

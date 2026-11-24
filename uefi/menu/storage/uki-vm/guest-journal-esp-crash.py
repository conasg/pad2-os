#!/usr/bin/env python3
"""Paired ext4 journal/VFAT publication crash witness. VM only, no live adapter."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import struct
import time

POINTS = ('intent_ack', 'directory_flushed', 'registry_committed')
TXN = 'b6' * 16
IDENTITY = {'partition': 16, 'start': 100000, 'size': 1000000, 'guid': '13583fae-a3f9-57f3-a971-76d7154ed8f5'}


def module(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), '/app/' + name + '.py')
    result = importlib.util.module_from_spec(spec); spec.loader.exec_module(result); return result


def main():
    assert os.getuid() == 0 and os.uname().release == '7.3.0-camerapm'
    assert Path('/proc/device-tree/model').read_bytes().rstrip(b'\0') == b'linux,dummy-virt'
    devices = {}
    for serial, size in [('PAD2_JOURNAL_ONLY', '262144'), ('PAD2_PAIRED_ESP_ONLY', '1048576')]:
        found = []
        for _ in range(100):
            found = [p for p in Path('/sys/block').glob('vd*') if (p / 'serial').read_text().strip() == serial]
            if found: break
            time.sleep(0.05)
        assert len(found) == 1, {'serial': serial, 'found': [str(p) for p in found]}
        for suffix, value in [('size', size), ('queue/logical_block_size', '4096')]:
            assert (found[0] / suffix).read_text().strip() == value
        devices[serial] = '/dev/' + found[0].name
    journal_device, esp_device = devices['PAD2_JOURNAL_ONLY'], devices['PAD2_PAIRED_ESP_ONLY']
    assert journal_device != esp_device
    print('PAD2 PAIRED DEVICE BINDINGS ' + json.dumps(devices), flush=True)
    args = dict(item.split('=', 1) for item in Path('/proc/cmdline').read_text().split() if '=' in item)
    point, recovering = args['pad2.cut'], args.get('pad2.journal.recover') == '1'; assert point in POINTS
    jm, entries, pub, protocol = [module(n) for n in ('update-journal', 'managed-entries', 'publish-uki-offline', 'publish-intent')]
    item = json.loads(Path('/app/inputs.json').read_text())['fixture']
    assert hashlib.sha256(Path('/app/' + item['file']).read_bytes()).hexdigest() == item['sha256']
    initial = entries.encode({'timeout': 5, 'entries': [{'number': 0, 'label': 'Android', 'kind': 'android'}, {'number': 1, 'label': 'Previous Linux', 'kind': 'linux'}]}, 31)
    root = Path('/esp/PAIRED'); journal_path = Path('/journal-root/transaction')

    def inspect():
        return json.loads(subprocess.check_output(['/app/writer', '--inspect', str(root / 'EFI/PAD2/BOOT0.BIN'), str(root / 'EFI/PAD2/BOOT1.BIN')], text=True))

    if not recovering:
        subprocess.run(['/usr/sbin/mkfs.ext4', '-F', '-b', '4096', '-E', 'lazy_itable_init=0,lazy_journal_init=0', journal_device], check=True)
        subprocess.run(['/usr/sbin/mkfs.fat', '-F', '32', '-S', '4096', '-s', '1', esp_device], check=True)
    else:
        assert Path('/sys/block', Path(esp_device).name, 'ro').read_text().strip() == '1'
    subprocess.run(['mount', '-t', 'ext4', '-o', 'rw,nosuid,nodev,noexec', journal_device, '/journal-root'], check=True)
    subprocess.run(['mount', '-t', 'vfat', '-o', ('ro' if recovering else 'rw,flush') + ',nosuid,nodev,noexec', esp_device, '/esp'], check=True)
    if not recovering:
        (root / 'EFI/Linux').mkdir(parents=True); (root / 'EFI/PAD2').mkdir()
        (root / '.pad2-offline-esp.json').write_text(json.dumps({'format': 'PAD2-OFFLINE-ESP-1', 'identity': IDENTITY}))
        (root / '.pad2-update.lock').touch()
        (root / 'EFI/PAD2/BOOT0.BIN').write_bytes(initial); (root / 'EFI/PAD2/BOOT1.BIN').write_bytes(bytes(65536))
        (root / 'EFI/Linux/OLD.BIN').write_bytes(b'accepted previous fixture')
        journal_path.mkdir(mode=0o700)
    journal = jm.Journal(journal_path, TXN, journal_path.stat().st_dev, root.stat().st_dev, create=not recovering)
    if not recovering:
        tail = journal.append('intent', {'scope': 'VM-only paired filesystems', 'image_sha256': item['sha256']}, 0, jm.ZERO)['record']['checksum']
        os.sync(); assert inspect()['generation'] == 31
        print('PAD2 PAIRED BASELINE VERIFIED', flush=True)

        def cut(event):
            if event == point:
                print('PAD2 PAIRED CUT READY ' + point, flush=True)
                while True: time.sleep(1)

        def acknowledge(request):
            assert not (root / 'EFI/Linux' / request['stage']).exists()
            answer = protocol.acknowledge(request, journal.append('stage_create_intent', request, 1, tail))
            cut('intent_ack')
            return answer

        pub.publish(root, '/app/' + item['file'], item['sha256'], 'caihong', item['release'], 'New Linux fixture', IDENTITY, '/app/writer', cut, intent=acknowledge, transaction=TXN)
        raise AssertionError('Requested boundary not reached')

    state = journal.inspect(); assert len(state['records']) == 2 and not state['pending']
    assert state['write_authorized'] is False
    assert state['records'][0]['details'] == {'scope': 'VM-only paired filesystems', 'image_sha256': item['sha256']}
    record = state['records'][1]; assert record['event'] == 'stage_create_intent'
    request = record['details']; protocol.validate(request)
    assert request['transaction'] == TXN and request['image_sha256'] == item['sha256'] and request['identity'] == IDENTITY
    target = root / 'EFI/Linux' / request['target']; stage = root / 'EFI/Linux' / request['stage']
    registry = inspect(); expected = 32 if point == 'registry_committed' else 31
    assert registry['generation'] == expected and registry['timeout'] == 5
    assert registry['order'] == ([0, 1, 2] if expected == 32 else [0, 1])
    def load_options(blob):
        length = struct.unpack_from('<I', blob, 12)[0]
        assert len(blob) == 65536 and length <= 61440 - 32
        at, end, result = 32, 32 + length, {}
        while at < end:
            assert at + 8 <= end
            kind, number, size = struct.unpack_from('<HHI', blob, at); at += 8
            assert at + size <= end
            if kind == 4:
                assert number not in result; result[number] = blob[at:at+size]
            at += (size + 3) & ~3
        assert at == end
        return result
    actual_options = load_options((root / ('EFI/PAD2/BOOT' + str(registry['slot']) + '.BIN')).read_bytes())
    if expected == 32:
        expected_option = entries.encode({'entries': [dict(IDENTITY, number=2, label='New Linux fixture', kind='efi', path='\\EFI\\Linux\\' + request['target'])]}, 1)
        assert actual_options[2] == load_options(expected_option)[2]
    else:
        assert 2 not in actual_options
    assert (root / 'EFI/PAD2/BOOT0.BIN').read_bytes() == initial and (root / 'EFI/Linux/OLD.BIN').read_bytes() == b'accepted previous fixture'
    if point == 'intent_ack':
        assert not target.exists() and not stage.exists()
    else:
        assert target.is_file() and hashlib.sha256(target.read_bytes()).hexdigest() == item['sha256'] and not stage.exists()
    # Never delete a published image merely because the journal is behind.
    outcome = 'committed_payload_preserved' if expected == 32 else 'not_committed_no_cleanup_attempted'
    journal.close(); subprocess.run(['umount', '/esp'], check=True); subprocess.run(['umount', '/journal-root'], check=True)
    checks = {}
    for tool, disk, allowed in [('e2fsck', journal_device, (0,)), ('fsck.fat', esp_device, (0, 1))]:
        cmd = ['/usr/sbin/' + tool] + (['-f', '-n'] if tool == 'e2fsck' else ['-n']) + [disk]
        result = subprocess.run(cmd, capture_output=True, text=True); assert result.returncode in allowed, result.stdout + result.stderr
        checks[tool] = {'returncode': result.returncode, 'output': result.stdout + result.stderr}
    print('PAD2_PAIRED_RECOVERY ' + json.dumps({'status': 'PAIRED RECOVERY PASS', 'point': point, 'journal': state, 'registry': registry,
          'publication_outcome': outcome, 'checks': checks, 'esp_read_only': True, 'cleanup_attempted': False,
          'registered_load_option_checked': True,
          'scope': 'Offline marker + fixture identity, no enrollment/write-enable/mount-coordinator authority; ext4 replay on copy, ESP observed read-only'}), flush=True)


if __name__ == '__main__': main()

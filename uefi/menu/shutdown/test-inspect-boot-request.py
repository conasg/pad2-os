#!/usr/bin/env python3
import importlib.util
import tempfile
from pathlib import Path

spec = importlib.util.spec_from_file_location('request_review', Path(__file__).with_name('inspect-boot-request.py'))
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


def rejected(call):
    try:
        call()
    except ValueError:
        return
    raise AssertionError('unsafe input accepted')


def main():
    b = bytearray(4096)
    b[:13] = b'boot-recovery'
    b[64:84] = b'recovery\n--fastboot\n\0'
    # Preserve unrelated vendor and stage bytes in every proposed change.
    b[832:837] = b'stage'
    b[2048:] = bytes([0xa5]) * 2048
    report = m.inspect(bytes(b), True)
    assert report['pending_command'] and not report['test_preflight_clear']
    assert all(i < 32 or 64 <= i < 832 for i in report['offline_repair_plan']['changed_offsets'])
    b[:32] = bytes(32)
    assert m.inspect(bytes(b), True)['dangling_fastboot_arguments']
    assert not m.inspect(bytes(b))['test_preflight_clear']
    b[64:832] = bytes(768)
    assert m.inspect(bytes(b))['test_preflight_clear']
    rejected(lambda: m.inspect(bytes(b), True))
    b[1] = 1
    assert not m.inspect(bytes(b))['test_preflight_clear']
    rejected(lambda: m.inspect(bytes(b), True))
    for command, args in [('boot-recovery', 'recovery\n--wipe_data\n'), ('bootonce-bootloader', 'recovery\n--fastboot\n')]:
        x = bytearray(4096)
        x[:len(command)] = command.encode()
        x[64:64+len(args)] = args.encode()
        rejected(lambda: m.inspect(bytes(x), True))
    for size in (0, 2047, 2049, 4095, 4097):
        rejected(lambda: m.inspect(bytes(size)))
    assert m.inspect(bytes(2048))['test_preflight_clear']
    with tempfile.TemporaryDirectory() as d:
        p = Path(d) / 'snapshot'
        p.write_bytes(bytes(b))
        assert m.read_snapshot(p) == bytes(b)
        link = Path(d) / 'link'
        link.symlink_to(p)
        rejected(lambda: m.read_snapshot(link))
        rejected(lambda: m.read_snapshot(Path(d)))
    print('PASS: saved-snapshot parsing, dangling arguments, strict preflight, scoped plan, unrelated bytes and unsafe-input refusals')


if __name__ == '__main__':
    main()

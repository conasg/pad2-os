#!/usr/bin/env python3
"""Offline collector tests; no ADB process or device access."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location('collector', Path(__file__).with_name('capture-next-boot-mode.py'))
collector = importlib.util.module_from_spec(spec)
spec.loader.exec_module(collector)


class CollectorTests(unittest.TestCase):
    def test_duplicate_conflicts_are_retained(self):
        self.assertEqual(collector.selected_fields('oplusboot.mode=charger androidboot.mode=normal oplusboot.mode=reboot'), [
            {'key': 'oplusboot.mode', 'value': 'charger'},
            {'key': 'androidboot.mode', 'value': 'normal'},
            {'key': 'oplusboot.mode', 'value': 'reboot'}])

    def test_bootconfig_quotes_nul_and_unrelated_identifiers(self):
        self.assertEqual(collector.selected_fields('androidboot.serialno=private\nandroidboot.mode = "charger";\nandroidboot.force_normal_boot = "1"\0'), [
            {'key': 'androidboot.mode', 'value': 'charger'},
            {'key': 'androidboot.force_normal_boot', 'value': '1'}])

    def test_similar_keys_are_not_modes(self):
        self.assertEqual(collector.selected_fields('xoplusboot.mode=charger androidboot.mode_extra=normal'), [])

    def capture(self, *, changed=False, unavailable=False, oversize=False):
        boot_reads = 0
        commands = []

        def run(argv, **kwargs):
            nonlocal boot_reads
            command = argv[3:]
            commands.append(command)
            if command == ['get-state']:
                data, status = b'device\n', 0
            elif command == ['shell', 'cat', '/proc/sys/kernel/random/boot_id']:
                boot_reads += 1
                data, status = (b'boot-b' if changed and boot_reads == 2 else b'boot-a'), 0
            elif command[:2] == ['shell', 'getprop'] and command[2] in collector.PROPS:
                data, status = b'', 0
            elif command[:4] == ['exec-out', 'head', '-c', '65537'] and command[4] in collector.SOURCES.values():
                data, status = b'oplusboot.mode=charger', 0
                if unavailable:
                    data, status = b'Permission denied', 1
                elif oversize:
                    data = b'x' * 65537
            else:
                self.fail('Unexpected device command: ' + repr(command))
            return subprocess.CompletedProcess(argv, status, stdout=data, stderr=b'')

        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / 'evidence'
            with patch.object(sys, 'argv', ['collector', '--output', str(output)]), \
                 patch.object(collector.shutil, 'which', return_value='/fake/adb'), \
                 patch.object(collector.subprocess, 'run', side_effect=run), patch('builtins.print'):
                collector.main()
            result = json.loads((output / 'boot-context.json').read_text())
        self.assertTrue(commands)
        return result

    def test_same_boot_whitelisted_read_only_calls(self):
        result = self.capture()
        self.assertTrue(result['sameBootIdentityVerified'])
        self.assertFalse(result['deviceWrites'])
        self.assertEqual(result['sources']['cmdline']['fields'][0]['value'], 'charger')

    def test_boot_change_invalidates_capture(self):
        self.assertFalse(self.capture(changed=True)['sameBootIdentityVerified'])

    def test_permission_denial_is_unavailable_not_normal(self):
        source = self.capture(unavailable=True)['sources']['cmdline']
        self.assertFalse(source['available'])
        self.assertEqual(source['fields'], [])

    def test_oversize_is_not_partially_interpreted(self):
        source = self.capture(oversize=True)['sources']['cmdline']
        self.assertTrue(source['oversize'])
        self.assertFalse(source['available'])
        self.assertEqual(source['fields'], [])


if __name__ == '__main__':
    unittest.main()

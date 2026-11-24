#!/usr/bin/env python3
"""Read-only Linux inventory for planning an ESP. Never changes storage.
Run over SSH stdin or locally on Linux; stdout is the complete JSON report.
No credentials, user files, filesystem repair, resize or mount commands.
"""
import json
import os
import subprocess
import sys
from datetime import datetime, timezone


def read_command(args):
    try:
        p = subprocess.run(args, text=True, capture_output=True, timeout=30)
        return {"command": args, "returncode": p.returncode,
                "stdout": p.stdout, "stderr": p.stderr}
    except (OSError, subprocess.TimeoutExpired) as exc:
        return {"command": args, "error": str(exc)}


def main():
    device = os.path.realpath('/dev/disk/by-partlabel/linux')
    report = {"utc": datetime.now(timezone.utc).isoformat(),
              "scope": "read-only inventory; not authorization or proof that resizing is safe",
              "linuxDevice": device,
              "checks": []}
    commands = [
        ['findmnt', '--json', '-o', 'SOURCE,TARGET,FSTYPE,OPTIONS'],
        ['lsblk', '--json', '--bytes', '-o',
         'NAME,PATH,TYPE,SIZE,LOG-SEC,PHY-SEC,FSTYPE,LABEL,UUID,PARTLABEL,PARTUUID,MOUNTPOINTS'],
        ['df', '-B1', '/', '/boot'],
    ]
    if os.path.exists(device):
        commands += [['blockdev', '--getsize64', device],
                     ['blockdev', '--getss', device],
                     ['blkid', '-p', device],
                     ['dumpe2fs', '-h', device]]
        parent = read_command(['lsblk', '-ndo', 'PKNAME', device])
        report['parentLookup'] = parent
        name = parent.get('stdout', '').strip()
        if parent.get('returncode') == 0 and name and '/' not in name and not any(c.isspace() for c in name):
            commands += [['sfdisk', '--json', '/dev/' + name]]
    else:
        report['missingLinuxPartition'] = True
    report['checks'] = [read_command(command) for command in commands]
    json.dump(report, sys.stdout, indent=2)
    print()


if __name__ == '__main__':
    main()

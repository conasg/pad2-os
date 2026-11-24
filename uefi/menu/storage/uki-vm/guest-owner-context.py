#!/usr/bin/env python3
"""Combine context API, unchanged inspector health regressions and real udev.

Guarded VM only; inherited health regression deliberately toggles/restores a FAT
boot dirty flag in its disposable overlay. Context API itself remains read-only.
"""
import subprocess
for command in [['/owner-probe'],['/usr/bin/python3','/health-regression.py'],['/usr/bin/python3','/owner-event.py']]:
    subprocess.run(command,check=True,timeout=240)
print('PAD2 OWNER CONTEXT COMBINED PASS',flush=True)

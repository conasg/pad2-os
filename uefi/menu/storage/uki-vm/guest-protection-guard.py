#!/usr/bin/env python3
"""VM-only protection guard plus existing context/health and owner-death suites."""
import hashlib,subprocess
from pathlib import Path
subprocess.run(['/owner-probe'],check=True,timeout=60)
paths=['/mount-guard.py','/fsck.fat','/bad-checker','/slow-checker','/exec-witness.py']
subprocess.run(['/health-context-probe',*[hashlib.sha256(Path(p).read_bytes()).hexdigest() for p in paths]],check=True,timeout=240)
subprocess.run(['/guard-probe'],check=True,timeout=60)
subprocess.run(['/usr/bin/python3','/health-regression.py'],check=True,timeout=180)
subprocess.run(['/usr/bin/python3','/owner-event.py'],check=True,timeout=60)
subprocess.run(['/usr/bin/python3','/guard-event.py'],check=True,timeout=90)
print('PAD2 NATIVE PROTECTION GUARD COMBINED PASS',flush=True)

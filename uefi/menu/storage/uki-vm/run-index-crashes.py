#!/usr/bin/env python3
"""Kill only owned guests at active-index boundaries; replay disposable copies."""
import argparse
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess

ARM = tuple('active_' + p for p in ('created', 'written', 'file_flushed', 'before_install', 'installed', 'directory_flushed')) + ('arm_returned',)
RETIRE = tuple('completed_' + p for p in ('created', 'written', 'file_flushed', 'before_install', 'installed', 'directory_flushed')) + ('active_unlinked', 'retirement_flushed', 'retire_returned')
POINTS = ARM + RETIRE


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name+'.py'))
    result = importlib.util.module_from_spec(spec); spec.loader.exec_module(result); return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--kernel', type=Path, required=True); p.add_argument('--initramfs', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True); p.add_argument('--timeout', type=int, default=180)
    p.add_argument('--points', nargs='+', choices=POINTS, default=POINTS)
    a=p.parse_args(); base, cuts = load('run-journal-crashes'), load('run-vfat-crashes')
    kernel, initrd, out = a.kernel.resolve(), a.initramfs.resolve(), a.output.resolve()
    assert cuts.digest(kernel) == '4cd2b6b49271f19b20f1a994273acbb709a0c759bf93b52024fd1d239a3d71b8'
    out.mkdir(parents=True, exist_ok=False); results=[]
    for point in a.points:
        case = out/point; case.mkdir(); original=case/'preserved-crash.img'
        with original.open('xb') as f:f.truncate(128*1024*1024)
        cut=cuts.stop_at_marker(base.command(kernel,initrd,original,point,False),case/'cut.log','PAD2 INDEX CUT READY '+point,a.timeout)
        assert 'PAD2 INDEX BASELINE VERIFIED' in (case/'cut.log').read_text(errors='replace')
        before=cuts.digest(original); replay=case/'replay-copy.img';shutil.copyfile(original,replay);reports=[]
        for repeat in (1,2):
            cmd=base.command(kernel,initrd,replay,point,True)
            if repeat == 2:
                cmd[cmd.index('-append')+1] += ' pad2.index.repeat=1'
            log=case/f'recovery-{repeat}.log'
            with log.open('wb') as f:run=subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT,timeout=a.timeout)
            content=log.read_text(errors='replace')
            if run.returncode or 'PAD2 JOURNAL VM FAIL' in content:raise RuntimeError(content[-9000:])
            marker='PAD2_INDEX_RECOVERY '
            report=json.loads(next(line[len(marker):] for line in content.splitlines() if line.startswith(marker)))
            assert report['status']=='INDEX CRASH RECOVERY PASS' and report['point']==point
            if repeat==2:assert report['before']['snapshot']==reports[0]['guest']['final']['snapshot']
            reports.append({'command':cmd,'guest':report})
        assert cuts.digest(original)==before
        result={'status':'PASS','point':point,'cut':cut,'preserved_crash_sha256':before,'original_unchanged':True,'recoveries':reports}
        (case/'result.json').write_text(json.dumps(result,indent=2)+'\n');results.append(result)
        print(point+': abrupt cut, explicit index recovery and repeat reboot PASS',flush=True)
    (out/'result.json').write_text(json.dumps({'status':'INDEX EXT4 CRASH VM PASS','kernel_sha256':cuts.digest(kernel),'initramfs_sha256':cuts.digest(initrd),'cases':results,
         'limits':'File-backed ext4 only; synthetic terminal callback, no ESP/enrollment/native cleanup, physical power loss or full update coordinator proof.'},indent=2)+'\n')


if __name__=='__main__':main()

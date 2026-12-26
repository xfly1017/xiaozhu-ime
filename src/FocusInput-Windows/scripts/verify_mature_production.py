"""Verify both production architectures and identical synthetic candidate pools."""
from pathlib import Path
import hashlib
import json
import subprocess
import uuid

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build-mature-adapter'/('production-verify-'+uuid.uuid4().hex)
WORK.mkdir(parents=True)
results = []
pools = {}
assets = {}
for arch, folder in [('x64', 'build-mature-production'), ('x86', 'build-mature-production-x86')]:
    binary = ROOT/folder/'bin'
    assets[arch] = {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                    for p in (binary/'resources/share/mature/assets').iterdir() if p.is_file()}
    commands = [[name] for name in ['focus_tests.exe', 'focus_mobile_engine_tests.exe', 'focus_tsf_com_tests.exe']]
    commands += [['focus_mature_engine_tests.exe', str(binary/'resources/share'), str(WORK/(arch+'-learning'))],
                 ['focus_mature_engine_tests.exe', str(binary/'resources/share'), str(WORK/(arch+'-pool')), '--pool']]
    for index, command in enumerate(commands):
        log = WORK/(arch+'-'+str(index)+'.log')
        with log.open('wb') as output:
            result = subprocess.run([str(binary/command[0]), *command[1:]], cwd=binary,
                                    stdout=output, stderr=subprocess.STDOUT, timeout=120)
        results.append(dict(arch=arch, command=command[0], pool=index==4, exit=result.returncode))
        print(arch, command[0], 'pool' if index==4 else '', result.returncode, flush=True)
        if result.returncode:
            print(log.read_text(encoding='utf-8', errors='replace')[-2500:])
        if index == 4:
            pools[arch] = log.read_bytes()
same_assets = assets['x64'] == assets['x86']
same_candidates = pools['x64'] == pools['x86'] and bool(pools['x64'])
report = dict(results=results, identicalAssets=same_assets, identicalCandidatePools=same_candidates,
              assets=assets, poolHashes={k:hashlib.sha256(v).hexdigest() for k,v in pools.items()})
(WORK/'results.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
print('IDENTICAL_ASSETS', same_assets, 'IDENTICAL_CANDIDATE_POOLS', same_candidates)
print('REPORT', WORK/'results.json')
raise SystemExit(0 if same_assets and same_candidates and all(r['exit']==0 for r in results) else 1)

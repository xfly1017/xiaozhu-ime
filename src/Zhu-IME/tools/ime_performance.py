"""Read bounded, content-free IME timings from the authorized debug device."""
import argparse
import collections
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--serial', default='UJK0220525014607')
args = parser.parse_args()
groups = collections.defaultdict(list)
for name in ('ime-performance.previous.tsv', 'ime-performance.tsv'):
    result = subprocess.run(['adb', '-s', args.serial, 'exec-out', 'run-as',
                             'co.heyin.focusime', 'cat', 'files/' + name],
                            capture_output=True, encoding='utf-8', timeout=15)
    if result.returncode:
        print(name + ': unavailable (not yet recorded or debug access unavailable)')
        continue
    for line in result.stdout.splitlines():
        parts = line.split('\t')
        if len(parts) != 5:
            continue
        try:
            _, stage, length, elapsed, queue = parts
            groups[stage].append((int(elapsed), int(queue)))
        except ValueError:
            continue
for stage, rows in sorted(groups.items()):
    values = sorted(row[0] for row in rows)
    percentile = lambda p: values[min(len(values)-1, int((len(values)-1)*p))]
    print(f'{stage}: n={len(values)} p50={percentile(.50)}ms '
          f'p95={percentile(.95)}ms p99={percentile(.99)}ms max={values[-1]}ms '
          f'over16ms={sum(v > 16 for v in values)} '
          f'queueMax={max(row[1] for row in rows)}ms')
if not groups:
    print('No timing samples; activate the updated keyboard and type first.')

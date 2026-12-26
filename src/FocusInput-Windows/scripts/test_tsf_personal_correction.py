"""Run real TSF keys and number selection with an isolated learning directory."""
import os
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
for private in (False, True):
    with tempfile.TemporaryDirectory(prefix='focus-tsf-correction-') as temporary:
        env = os.environ.copy(); env['FOCUS_TSF_TEST_USER_DIR'] = temporary
        command = [str(root / 'build-core-release/bin/focus_tsf_host_test.exe'), '--correction-test']
        if private: command.append('--private-scope')
        result = subprocess.run(command, env=env, capture_output=True, encoding='utf-8', errors='replace')
        print(result.stdout)
        path = Path(temporary) / 'corrections-v1.tsv'
        learned = path.is_file() and 'yuo\tyou\t3' in path.read_text(encoding='utf-8')
        print('private_scope=' + str(private) + ' isolated_yuo_to_you_count_three=' + str(learned))
        if result.returncode or learned == private:
            raise SystemExit(1)

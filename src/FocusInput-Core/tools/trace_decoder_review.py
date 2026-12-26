"""Instrument only an isolated source copy; never install or read user learning."""
from pathlib import Path
import hashlib
import json
import os
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT/'build/path-review-20261101'
SOURCE = OUT/'source'
SOURCE.mkdir(parents=True, exist_ok=True)
for name in ['src','include','tests']:
    shutil.copytree(ROOT/name, SOURCE/name, dirs_exist_ok=True)
(SOURCE/'tools').mkdir(exist_ok=True)
for name in ['CMakeLists.txt','tools/merge_learning.cpp']:
    shutil.copy2(ROOT/name,SOURCE/name)
p = SOURCE/'src/focus_core.cpp'
s = p.read_text(encoding='utf-8')
begin = s.index('std::vector<Candidate> Core::WordCandidates')
end = s.index('void Core::RecordSelection', begin)
part = s[begin:end]
part = part.replace('  uint32_t previous =', '''  const char* target_env = std::getenv("FOCUS_TRACE_TARGET");
  std::string goal;
  const std::string hex = target_env ? target_env : "";
  for (size_t i = 0; i + 1 < hex.size(); i += 2)
    goal.push_back(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
  auto trace = [&](const char* stage, size_t pos, const Path& path) {
    if (!goal.empty() && !path.word.empty() && goal.compare(0, path.word.size(), path.word) == 0)
      std::cerr << "TRACE\\t" << raw << '\\t' << stage << '\\t' << pos << '\\t'
                << path.word << '\\t' << path.score << '\\t' << path.supported
                << '\\t' << path.coherent << '\\n';
  };
  uint32_t previous =''',1)
part = part.replace('    prune(paths[start]);', '''    for (const auto& path : paths[start]) trace("before-prune", start, path);
    prune(paths[start]);
    for (const auto& path : paths[start]) trace("after-prune", start, path);''',1)
part = part.replace('      if (found == index.end()) continue;', '''      if (found == index.end()) continue;
      for (size_t rank = 0; rank < found->second.size(); ++rank) {
        const auto& entry = entries_[found->second[rank]];
        if (!goal.empty() && goal.find(entry.word) != std::string::npos)
          std::cerr << "DICT\\t" << raw << '\\t' << start << '\\t' << stop << '\\t'
                    << entry.word << '\\t' << rank << '\\n';
      }''',1)
part = part.replace('          if (duplicate == target.end())', '          trace("generated", stop, next);\n          if (duplicate == target.end())',1)
part = part.replace('  prune(paths.back());', '''  for (const auto& path : paths.back()) trace("full-before-prune", raw.size(), path);
  prune(paths.back());
  for (const auto& path : paths.back()) trace("full-after-prune", raw.size(), path);''',1)
part = part.replace('    if (!path.supported || path.score < paths.back().front().score - 1.0) continue;', '''    trace(!path.supported ? "reject-support" :
        path.score < paths.back().front().score - 1.0 ? "reject-score" : "accepted",
        raw.size(), path);
    if (!path.supported || path.score < paths.back().front().score - 1.0) continue;''',1)
part = part.replace('  return result;', '''  for (const auto& candidate : result)
    std::cerr << "RETURN\\t" << raw << '\\t' << candidate.word << '\\t'
              << candidate.suffix << '\\t' << candidate.match_cost << '\\n';
  return result;''')
s = '#include <iostream>\n#include <cstdlib>\n'+s[:begin]+part+s[end:]
p.write_text(s,encoding='utf-8')
p = SOURCE/'src/typo_learning.cpp'
s = p.read_text(encoding='utf-8')
begin = s.index('std::vector<Candidate> Core::ArrangeCandidates')
end = s.index('void Core::RecordCandidateChoice', begin)
part = s[begin:end]
part = part.replace('  size_t phrases = 0;', '''  if (std::getenv("FOCUS_TRACE_TARGET")) {
    for (size_t i = 0; i < ranked.size(); ++i)
      std::cerr << "RANK\\t" << raw << '\\t' << i << '\\t' << ranked[i].word
                << '\\t' << ranked[i].suffix << '\\t' << ranked[i].match_cost << '\\n';
  }
  size_t phrases = 0;''')
s = '#include <iostream>\n#include <cstdlib>\n'+s[:begin]+part+s[end:]
p.write_text(s,encoding='utf-8')
p = SOURCE/'tests/focus_core_probe.cpp'
p.write_text(p.read_text(encoding='utf-8').replace('i < 10','i < candidates.size()'),encoding='utf-8')
cmake = 'D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
build = OUT/'build'
subprocess.run([cmake,'-S',str(SOURCE),'-B',str(build),'-G','Visual Studio 17 2022','-A','x64'],check=True,stdout=subprocess.DEVNULL)
subprocess.run([cmake,'--build',str(build),'--config','Release','--target','focus_core_probe'],check=True,stdout=subprocess.DEVNULL)
assets = ROOT.parent/'Zhu-IME/app/src/main/assets/ime'
cases = [('biijaoqiang','比较强'),('bijiaoqiang','比较强'),
         ('zhinengjiuzheng','智能纠正'),('buzhaojigaidaima','不着急改代码'),
         ('gaidaima','改代码'),('daima','代码'),('buzhaoji','不着急')]
rows=[]
for raw,goal in cases:
    env=dict(os.environ,FOCUS_WORD_MODEL=str(assets/'word-model.bin'),FOCUS_TRACE_TARGET=goal.encode('utf-8').hex())
    for name in ['FOCUS_CONTEXT_MODEL','FOCUS_INPUT_CONTEXT','FOCUS_INPUT_CONTEXT_HEX']:
        env.pop(name,None)
    command=[str(build/'Release/focus_core_probe.exe')]+[str(assets/n) for n in
        ['aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml']]
    run=subprocess.run(command+['--details',raw],env=env,capture_output=True,text=True,encoding='utf-8',check=True)
    (OUT/(raw+'.trace.tsv')).write_text(run.stderr,encoding='utf-8')
    parts=run.stdout.strip().split('\t')
    candidates=[dict(zip(['word','suffix','label'],bytes.fromhex(x).decode('utf-8').split('\0'))) for x in parts[1:]]
    trace=[l for l in run.stderr.splitlines() if l.startswith('TRACE\t')]
    full=[l for l in trace if l.split('\t')[4]==goal]
    rows.append(dict(raw=raw,target=goal,candidates=candidates,target_events=full,
                     prefix_events=trace[-30:]))
    print(raw, 'target-events',full,'top',candidates[:2],flush=True)
(OUT/'results.json').write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding='utf-8')
manifest={str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in
    list((ROOT/'src').glob('*.cpp'))+[assets/'word-model.bin']}
(OUT/'manifest.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')

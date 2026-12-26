"""Isolated decoder experiments; never edits or installs client models/code."""
import collections, json, os, re, shutil, statistics, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/decoder-experiment'
ASSETS = ROOT.parent / 'Zhu-IME/app/src/main/assets/ime'
CMAKE = Path('D:/dev/VS2022/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe')
cases = json.loads((ROOT/'data/model_eval_cases.json').read_text(encoding='utf-8'))
holdout = json.loads((ROOT/'data/model_eval_holdout.json').read_text(encoding='utf-8'))
examples = [dict(id='example-short',context='',pinyin='yichuli',expected=['已处理']),
            dict(id='example-long',context='',pinyin='yichulijieguoweizhun',expected=['以处理结果为准'])]
groups = collections.defaultdict(list)
for case in cases + holdout + examples: groups[case['context']].append(case)
original = (ROOT/'src/focus_core.cpp').read_text(encoding='utf-8')
results = []
variants = [('baseline',1,32),('beam64',1,64),('initial075',.75,32),('initial050',.5,32),('initial000',0,32)]
if '--mature' in sys.argv:
    OUT = ROOT / 'build/decoder-mature-experiment'
    variants = [(name,1,32) for name in ('baseline','eos','model-order','state-diversity','unknown-state')]
for name, scale, beam in variants:
    source = OUT/name/'source'
    source.mkdir(parents=True,exist_ok=True)
    for directory in ('src','include','tests'):
        shutil.copytree(ROOT/directory,source/directory,dirs_exist_ok=True)
    (source/'tools').mkdir(exist_ok=True)
    shutil.copy2(ROOT/'tools/merge_learning.cpp',source/'tools/merge_learning.cpp')
    shutil.copy2(ROOT/'CMakeLists.txt',source/'CMakeLists.txt')
    marker = '0.08 * std::min(8, SelectedCount(entry.word));'
    assert original.count(marker)==1
    modified = original.replace(marker, f'0.08 * std::min(8, SelectedCount(entry.word)) + (before.word.empty() ? ({scale} - 1.0) * word_model_.Score(0, 0, id) : 0.0);')
    modified = modified.replace('if (values.size() > 32) values.resize(32);',f'if (values.size() > {beam}) values.resize({beam});')
    if name == 'eos':
        modified = modified.replace('  prune(paths.back());', '  for (auto& path : paths.back()) path.score += word_model_.Score(path.previous2, path.previous, word_model_.Id("</s>"));\n  prune(paths.back());')
    if name == 'model-order':
        marker = 'for (size_t i = 0; i < std::min<size_t>(16, found->second.size()); ++i) {\n          const auto& entry = entries_[found->second[i]];'
        assert modified.count(marker) == 1
        modified = modified.replace(marker, '''auto ordered = found->second;
        std::stable_sort(ordered.begin(), ordered.end(), [&](size_t a, size_t b) {
          return word_model_.Score(before.previous2, before.previous, word_model_.Id(entries_[a].word)) >
                 word_model_.Score(before.previous2, before.previous, word_model_.Id(entries_[b].word));
        });
        for (size_t i = 0; i < std::min<size_t>(16, ordered.size()); ++i) {
          const auto& entry = entries_[ordered[i]];''')
    if name == 'state-diversity':
        modified = modified.replace('if (values.size() > 32) values.resize(32);', '''std::vector<Path> kept;
    for (const auto& value : values) {
      size_t same = 0;
      for (const auto& old : kept) if (old.previous == value.previous && old.previous2 == value.previous2) ++same;
      if (same < 2) kept.push_back(value);
      if (kept.size() == 32) break;
    }
    values = std::move(kept);''')
    if name == 'unknown-state':
        language_path = source/'src/word_language_model.cpp'
        language = language_path.read_text(encoding='utf-8')
        language = language.replace('return found == words_.end() ? 0 : found->second;', 'return found == words_.end() || !Find(found->second) ? 0 : found->second;')
        language_path.write_text(language,encoding='utf-8')
        modified = modified.replace('const auto id = word_model_.Id(entry.word);', 'const auto raw_id = word_model_.Id(entry.word);\n          const auto id = raw_id ? raw_id : word_model_.Id("<unk>");')
        modified = modified.replace('0.08 * std::min(8, SelectedCount(entry.word)) +', '(raw_id ? 0.0 : -1.0) + 0.08 * std::min(8, SelectedCount(entry.word)) +')
    (source/'src/focus_core.cpp').write_text(modified,encoding='utf-8')
    build = OUT/name/'build'
    subprocess.run([str(CMAKE),'-S',str(source),'-B',str(build),'-G','Visual Studio 17 2022','-A','x64'],check=True,stdout=subprocess.DEVNULL)
    subprocess.run([str(CMAKE),'--build',str(build),'--config','Release','--target','focus_core_probe'],check=True,stdout=subprocess.DEVNULL)
    rows=[]
    for context,items in groups.items():
        env=os.environ.copy();env.pop('FOCUS_INPUT_CONTEXT',None)
        env['FOCUS_INPUT_CONTEXT_HEX']=context.encode('utf-8').hex()
        env['FOCUS_CONTEXT_MODEL']=str(ASSETS/'word-model.bin')
        command=[str(build/'Release/focus_core_probe.exe'),*[str(ASSETS/n) for n in ('aosp_pinyin.dict.yaml','general_pinyin.dict.yaml','shared_pinyin.dict.yaml')],'--details',*dict.fromkeys(c['pinyin'].replace(' ','') for c in items)]
        run=subprocess.run(command,env=env,capture_output=True,encoding='utf-8',check=True)
        actual={}
        for line in run.stdout.splitlines():
            fields=line.split('\t');actual[fields[0]]=[bytes.fromhex(v).decode('utf-8').split('\0')[0] for v in fields[1:]]
        times={code:int(us)/1000 for code,us in re.findall(r'(\S+) query_us=(\d+)',run.stderr)}
        for c in items:
            code=c['pinyin'].replace(' ',''); words=actual[code]
            rows.append({**c,'actual':words[0] if words else '', 'top5':any(w in c['expected'] for w in words[:5]),'correct':bool(words) and words[0] in c['expected'],'ms':times[code]})
    sample=[r for r in rows if not r['id'].startswith('example-')]
    result={'variant':name,'correct':sum(r['correct'] for r in sample),'total':len(sample),'top5':sum(r['top5'] for r in sample),'p50_ms':statistics.median(r['ms'] for r in sample),'rows':rows}
    results.append(result)
    OUT.mkdir(parents=True,exist_ok=True)
    (OUT/'results.json').write_text(json.dumps(results,ensure_ascii=False,indent=2),encoding='utf-8')
    print(name,result['correct'],'/',len(sample),'top5',result['top5'],'p50',result['p50_ms'],flush=True)
    for r in rows:
        if r['id'].startswith('example-'): print(r['id'],r['actual'],flush=True)

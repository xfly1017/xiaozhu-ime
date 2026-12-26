"""Synthetic spelling coverage and consume/undo regression; no personal learning."""
import ctypes as C, json, os, sys, re
from pathlib import Path
BASE=Path(__file__).resolve().parents[1]/"build/mature-engine-baseline"
BUILD=Path(sys.argv[1]) if len(sys.argv)>1 else BASE/"native-edit-graph"
dirs=[os.add_dll_directory(str(p)) for p in [BUILD,BUILD/"bin",BASE/"windows-sdk/bin",BASE/"msys2/clang64/bin"] if p.exists()]
d=C.CDLL(str(BUILD/"libmature_session_bridge.dll"))
P,N,G=C.c_void_p,C.c_size_t,C.c_uint64
for name,args,result in [("create",[C.c_char_p]*3,P),("destroy",[P],None),("clear",[P],C.c_int),("type",[P,C.c_char_p],C.c_int),("set_correction",[P,C.c_int],C.c_int),("count",[P],N),("generation",[P],G),("text",[P,C.c_int,N,P,N],N),("candidate_end",[P,N],N),("select",[P,N,G],C.c_int),("backspace",[P],C.c_int)]:
 f=getattr(d,"fm_"+name);f.argtypes=args;f.restype=result
s=d.fm_create(str(BASE/"native-data/sc.dict").encode(),str(BASE/"native-data/zh_CN.lm").encode(),None)
assert s
def text(field,index=0):
 n=d.fm_text(s,field,index,None,0);b=C.create_string_buffer(n);assert d.fm_text(s,field,index,b,n);return b.value.decode()
def query(raw,profile):
 assert d.fm_clear(s) and d.fm_set_correction(s,profile) and d.fm_type(s,raw.encode())
 return [(text(3,i),int(d.fm_candidate_end(s,i))) for i in range(d.fm_count(s))]
rows=[]
cases={"lue":"略掠","lve":"略掠","nue":"虐疟","nve":"虐疟","lv":"绿旅吕","nv":"女钕","lu":"路陆","nu":"怒奴","jue":"绝觉","jve":"绝觉","que":"却确","qve":"却确","xue":"学雪","xve":"学雪","yue":"月约","yve":"月约","ju":"居局","jv":"居局","qu":"去取","qv":"去取","xu":"需许","xv":"需许","yu":"于鱼","yv":"于鱼","ng":"嗯","lueshu":"略述","celue":"策略","nuedai":"虐待"}
try:
 for profile in [0,1,2]:
  for raw,targets in cases.items():
   pool=query(raw,profile)
   # Multi-character targets are a word; single-syllable targets are homophones.
   wanted=[targets] if raw in ["lueshu","celue","nuedai"] else list(targets)
   ok=all((w,len(raw)) in pool for w in wanted)
   rows.append(dict(profile=profile,raw=raw,targets=wanted,passed=ok))
  pool=query("lueshu",profile);index=pool.index(("略",3))
  assert d.fm_select(s,index,d.fm_generation(s))
  assert text(0)=="lueshu"
  assert d.fm_backspace(s) and text(0)=="lueshu"
  assert ("略述",6) in [(text(3,i),int(d.fm_candidate_end(s,i))) for i in range(d.fm_count(s))]
 # Audit canonical syllables against single-character dictionary candidates.
 source=(BASE/"libime-edit-graph/src/libime/pinyin/pinyindata.cpp").read_text(encoding="utf-8")
 syllables=sorted(set(re.findall(r'\{"([a-z]+)", PinyinInitial::\w+, PinyinFinal::\w+,\s*PinyinFuzzyFlag::None\}',source)))
 coverage=[]
 for raw in syllables:
  pool=query(raw,0)
  coverage.append(dict(raw=raw,characters=[w for w,end in pool if len(w)==1 and end==len(raw)]))
 (BASE/"canonical-syllable-coverage.json").write_text(json.dumps(coverage,ensure_ascii=False,indent=2),encoding="utf-8")
 print("CANONICAL",len(coverage),"NO_SINGLE_CHARACTER",[r["raw"] for r in coverage if not r["characters"]])
finally:d.fm_destroy(s)
out=BASE/"spelling-coverage.json";out.write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding="utf-8")
for r in rows:
 if not r["passed"]:print("FAIL",r)
print("CHECKS",len(rows),"PASS",sum(r["passed"] for r in rows),"REPORT",out)
raise SystemExit(0 if all(r["passed"] for r in rows) else 1)


"""Product learning bridge persistence on disposable synthetic profiles."""
import ctypes as C, tempfile, json
from evaluate_ninekey import Native, BASE, OUT, KEYS
checks={}
for word,reading in [('师兄好',"shi'xiong'hao"),('李小明',"li'xiao'ming"),('张晓林',"zhang'xiao'lin")]:
    with tempfile.TemporaryDirectory(prefix='focus-product-learning-') as folder:
        native=Native()
        learn=native.dll.fm_android_learn
        learn.argtypes=[C.c_void_p,C.c_char_p,C.c_char_p,C.c_char_p];learn.restype=C.c_int
        for _ in range(5):
            if not learn(native.s,word.encode(),reading.encode(),folder.encode()): raise RuntimeError('learning failed')
        native.close()
        native=Native();native.f['destroy'](native.s)
        native.s=native.f['create'](str(BASE/'native-data/sc.dict').encode(),str(BASE/'native-data/zh_CN.lm').encode(),folder.encode())
        try:
            result=native.query(reading.replace("'",'').translate(KEYS))
            checks[word]=result['candidates'][0]['word']==word and result['preedit']==reading.replace("'",' ')
        finally:native.close()
with tempfile.TemporaryDirectory(prefix='focus-long-learning-') as folder:
    native=Native();learn=native.dll.fm_android_learn
    learn.argtypes=[C.c_void_p,C.c_char_p,C.c_char_p,C.c_char_p];learn.restype=C.c_int
    try:
        assert learn(native.s,('师'*33).encode(),("'".join(['shi']*33)).encode(),folder.encode())
        checks['long-text-not-recorded']=(__import__('pathlib').Path(folder)/'words.sync').read_text(encoding='utf-8')=='focus-mature-learning-v1\n'
    finally:native.close()
report={'checks':checks,'scope':'product learning function; temporary synthetic profiles; reload and long-text bound'}
(OUT/'android-product-learning-native.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=True,indent=2))
raise SystemExit(0 if all(checks.values()) else 1)

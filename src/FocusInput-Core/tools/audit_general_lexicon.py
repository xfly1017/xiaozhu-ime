"""Compare packaged entries against the pinned upstream Jieba dictionary."""
import hashlib
from pathlib import Path
import tempfile
import urllib.request
from collections import Counter

SOURCE = 'https://raw.githubusercontent.com/fxsjy/jieba/67fa2e36/jieba/dict.txt'
def main():
    path = Path(tempfile.gettempdir()) / 'focus-jieba-67fa2e36.txt'
    if not path.exists():
        path.write_bytes(urllib.request.urlopen(SOURCE, timeout=45).read())
    data = path.read_bytes()
    print('upstream SHA256', hashlib.sha256(data).hexdigest())
    root = Path(__file__).resolve().parents[2]
    packaged = {}
    for name in ['aosp_pinyin.dict.yaml', 'general_pinyin.dict.yaml', 'shared_pinyin.dict.yaml']:
        text = (root/'Zhu-IME/app/src/main/assets/ime'/name).read_text(encoding='utf-8')
        for line in text.split('...\n',1)[1].splitlines():
            parts=line.split('\t')
            if len(parts)>=3: packaged.setdefault(parts[0], []).append(parts[1:3])
    upstream = {}
    for line in data.decode('utf-8').splitlines():
        word, freq, tag = line.split()
        upstream[word] = (int(freq), tag)
    missing = [(word,*value) for word,value in upstream.items()
               if word not in packaged and 2<=len(word)<=8 and all('\u4e00'<=c<='\u9fff' for c in word)]
    missing.sort(key=lambda x:(-x[1],x[0]))
    print('upstream',len(upstream),'missing',len(missing),'tags',Counter(x[2] for x in missing))
    print('missing top 30',missing[:30])
    print('missing idiom-tag top 30',[x for x in missing if x[2]=='i'][:30])
    for threshold in [2, 5, 10, 20, 50]:
        print('missing threshold', threshold, Counter(tag for _,freq,tag in missing if freq>=threshold))
    for word in ['是的','一目了然','一心一意','实事求是','亡羊补牢','画蛇添足','一鸣惊人','不可思议','理所当然','莫名其妙']:
        print(word,'upstream',upstream.get(word),'packaged',packaged.get(word))
    try:
        import pypinyin
        print('pypinyin',pypinyin.__version__)
    except ImportError: print('pypinyin unavailable')
if __name__=='__main__': main()

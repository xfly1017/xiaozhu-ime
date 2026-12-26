"""Range, suffix and undo contracts for generic syllable confirmation."""
import ctypes as C
import json
from evaluate_ninekey import Native, OUT
n=Native();checks=[]
options=n.dll.fm_phonetic_options;options.argtypes=[C.c_void_p,C.c_void_p,C.c_size_t];options.restype=C.c_size_t
confirm=n.dll.fm_confirm_phonetic;confirm.argtypes=[C.c_void_p,C.c_size_t,C.c_size_t,C.c_char_p,C.c_uint64];confirm.restype=C.c_int
def check(name,ok):checks.append({'name':name,'passed':bool(ok)})
def choose(spelling):
    length=options(n.s,None,0);data=C.create_string_buffer(length);options(n.s,data,length)
    values=[row.split('\t') for row in data.value.decode().splitlines()]
    row=next(row for row in values if row[3]==spelling)
    return confirm(n.s,int(row[1]),int(row[2]),row[3].encode(),int(row[0]))
try:
    n.query('74494664426');before=n.text(0);g=n.f['generation'](n.s)
    check('confirm-shi',choose('shi') and n.text(0)=="shi'94664426")
    check('confirmed-shi-preedit-no-raw-tail',not any(ch.isdigit() for ch in n.text(1)))
    check('confirmed-shi-preedit-key-roundtrip',n.text(1).replace(' ','').translate(__import__('evaluate_ninekey').KEYS)=='74494664426')
    check('stale-confirm-rejected',not confirm(n.s,4,9,b'xiong',g))
    check('confirm-xiong-preserves-tail',choose('xiong') and n.text(0)=="shi'xiong'426")
    check('confirmed-xiong-preedit',n.text(1).startswith('shi xiong ') and not any(ch.isdigit() for ch in n.text(1)))
    n.f['backspace'](n.s);check('undo-last-confirmation',n.text(0)=="shi'94664426")
    n.f['backspace'](n.s);check('undo-first-confirmation',n.text(0)==before)
    n.query('2664');choose('ao');check('ao-preserves-ni-tail',n.text(0)=="ao'64")
    n.f['backspace'](n.s);check('delete-restores-before-ao',n.text(0)=='2664')
    choose('bo');check('bo-reselection',n.text(0)=="bo'64")
    n.f['type'](n.s,b'426');n.f['backspace'](n.s)
    check('undo-confirmation-keeps-appended-tail',n.text(0)=='2664426')
    n.query('74494664426');choose('shi')
    values=[n.read('text',3,i) for i in range(n.f['count'](n.s))]
    index=values.index('师兄')
    check('word-select-after-confirm',n.f['select'](n.s,index,n.f['generation'](n.s)))
    n.f['backspace'](n.s);check('word-undo-keeps-confirmation',n.text(0)=="shi'94664426")
    n.f['backspace'](n.s);check('confirmation-undo-after-word-undo',n.text(0)=='74494664426')
finally:n.close()
(OUT/'phonetic-contracts.json').write_text(json.dumps(checks,indent=2),encoding='utf-8')
print(json.dumps(checks,indent=2));raise SystemExit(0 if all(c['passed'] for c in checks) else 1)

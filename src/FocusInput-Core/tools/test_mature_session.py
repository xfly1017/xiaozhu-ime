"""Session-contract checks against the unmodified upstream browser engine."""
import hashlib
import json
from playwright.sync_api import TimeoutError as PlaywrightTimeout


def run_contracts(page, out):
    page.evaluate('''() => {
      window.__bench={preedit:[],commits:[],candidates:[]};
      for (const name of ['setPreedit','commit','setCandidates']) {
        const original=fcitx[name];
        fcitx[name]=(...args)=>{
          if(name==='setPreedit') __bench.preedit.push(args);
          if(name==='commit') __bench.commits.push(args);
          if(name==='setCandidates') __bench.candidates=args[0];
          return original(...args);
        };
      }
      fcitx.setConfig('fcitx://config/inputmethod/pinyin',
        {Learning:'False',CloudPinyinEnabled:'False'});
    }''')
    rows=[]

    def snap():
        return page.evaluate('''() => ({value:document.querySelector('textarea').value,
          cursor:document.querySelector('textarea').selectionStart,
          trace:JSON.parse(JSON.stringify(__bench))})''')

    def check(name, passed, evidence):
        rows.append(dict(name=name,passed=bool(passed),evidence=evidence))
        (out/'session-contracts.json').write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding='utf-8')
        print('CONTRACT',name,bool(passed),flush=True)

    def reset():
        page.keyboard.press('Escape')
        page.locator('textarea').fill('')
        page.evaluate('''() => {__bench.preedit=[];__bench.commits=[];__bench.candidates=[];}''')

    reset()
    page.keyboard.type('bijiaoqiang')
    before=snap()
    print('CANDIDATE_SCHEMA',before['trace']['candidates'][:3],flush=True)
    candidates=before['trace']['candidates']
    index=next((i for i,c in enumerate(candidates) if c.get('text')=='比较'),None)
    check('prefix-choice-exists',index is not None,before)
    if index is not None:
        page.keyboard.press(str(index+1))
        selected=snap()
        check('prefix-does-not-commit',not selected['trace']['commits'],selected)
        check('prefix-retains-tail','比较' in selected['value'] and 'qiang' in selected['value'].replace(' ',''),selected)
        page.keyboard.press('Backspace')
        undone=snap()
        check('backspace-restores-selection',undone['value']==before['value'],undone)
        page.keyboard.press('Space')
        committed=snap()
        check('final-commit-once',committed['value']=='比较强' and len(committed['trace']['commits'])==1,committed)

    reset()
    page.keyboard.type('nihao')
    page.keyboard.press('Escape')
    cancelled=snap()
    check('cancel-without-commit',cancelled['value']=='' and not cancelled['trace']['commits'],cancelled)
    page.keyboard.type('daima')
    page.keyboard.press('Space')
    fresh=snap()
    check('fresh-after-cancel',fresh['value']=='代码',fresh)

    reset()
    page.keyboard.type('huoxuan')
    for _ in range(5):page.keyboard.press('ArrowLeft')
    page.keyboard.press('Backspace')
    page.keyboard.press('ArrowRight')
    page.keyboard.type('u')
    edited=snap()
    check('middle-edit',edited['value'].replace(' ','').replace("'",'')=='houxuan',edited)

    reset()
    page.keyboard.type('biijaoqiang')
    page.keyboard.press('Enter')
    raw=snap()
    check('enter-preserves-original',raw['value']=='biijaoqiang',raw)

    # A synthetic selection is learned only in this disposable browser profile.
    reset()
    page.evaluate("() => fcitx.setConfig('fcitx://config/inputmethod/pinyin',{Learning:'True'})")
    page.evaluate("() => fcitx.setConfig('fcitx://config/global',{Behavior:{AutoSavePeriod:'1'}})")
    config=page.evaluate("() => fcitx.getConfig('fcitx://config/global')")
    (out/'session-global-config.json').write_text(json.dumps(config,ensure_ascii=False,indent=2),encoding='utf-8')
    page.keyboard.type('bijiaoqiang')
    page.keyboard.press('Space')
    print('WAITING upstream one-minute autosave in disposable profile',flush=True)
    try:
        page.wait_for_function('''() => {
          try{return fcitx.Module.FS.stat('/home/web_user/.local/share/fcitx5/pinyin/user.history').size>0;}catch{return false;}
        }''',timeout=90000,polling=1000)
    except PlaywrightTimeout:
        check('learning-autosave-observed',False,
              'No user.history at expected path within 90 seconds; save scheduling/path remains unresolved.')
    page.evaluate('''async () => {
      fcitx.reload();
      await new Promise((resolve,reject)=>fcitx.Module.FS.syncfs(false,e=>e?reject(e):resolve()));
    }''')
    files=page.evaluate('''() => {
      const result={};const fs=fcitx.Module.FS;
      function visit(path){
        for(const n of fs.readdir(path)){
          if(n==='.'||n==='..')continue;
          const p=path+'/'+n;const s=fs.stat(p);
          if(fs.isDir(s.mode))visit(p);
          else if(p.includes('pinyin'))result[p]=Array.from(fs.readFile(p));
        }
      }
      visit('/home/web_user');return result;
    }''')
    hashes={p:dict(bytes=len(v),sha256=hashlib.sha256(bytes(v)).hexdigest()) for p,v in files.items()}
    check('learning-files-written',any(v['bytes']>0 for p,v in hashes.items() if p.endswith(('/user.history','/user.dict'))),hashes)
    (out/'learning-file-hashes.json').write_text(json.dumps(hashes,indent=2),encoding='utf-8')
    page.reload(wait_until='domcontentloaded')
    page.evaluate("async () => {const m=await import('./wasm/Fcitx5.js');await m.fcitxReady;}")
    restored=page.evaluate('''paths => {
      const result={};
      for(const p of paths){
        try{result[p]=Array.from(fcitx.Module.FS.readFile(p));}catch{}
      }
      return result;
    }''',list(files))
    restored_hashes={p:dict(bytes=len(v),sha256=hashlib.sha256(bytes(v)).hexdigest()) for p,v in restored.items()}
    data_paths=[p for p in hashes if p.endswith(('/user.history','/user.dict'))]
    check('learning-restored-after-page-reload',bool(data_paths) and all(
        restored_hashes.get(p)==hashes[p] for p in data_paths),restored_hashes)
    check('plugin-restored-after-page-reload',
          'chinese-addons' in page.evaluate('() => fcitx.getInstalledPlugins()'),
          page.evaluate('() => fcitx.getInstalledPlugins()'))
    print('SUMMARY',sum(r['passed'] for r in rows),'/',len(rows),flush=True)

"""Isolated headless Fcitx online baseline; synthetic inputs only."""
import json
import hashlib
import urllib.request
import sys
from pathlib import Path
from playwright.sync_api import sync_playwright

OUT=Path(__file__).resolve().parents[1]/'build/mature-engine-baseline'
plugin=OUT/'chinese-addons.zip'
if not plugin.exists():
    with urllib.request.urlopen('https://api.github.com/repos/fcitx-contrib/fcitx5-plugins/releases/tags/js',timeout=30) as response:
        release=json.load(response)
    asset=next(a for a in release['assets'] if a['name']=='chinese-addons.zip')
    with urllib.request.urlopen(asset['browser_download_url'],timeout=60) as response:
        data=response.read()
    if asset.get('digest'):
        assert 'sha256:'+hashlib.sha256(data).hexdigest()==asset['digest']
    plugin.write_bytes(data)
    (OUT/'plugin-manifest.json').write_text(json.dumps(asset,indent=2),encoding='utf-8')
with sync_playwright() as p:
    browser=p.chromium.launch(channel='chrome',headless=True)
    page=browser.new_page()
    if '--contracts' in sys.argv:
        page.add_init_script('''(() => {
          let engine;
          Object.defineProperty(globalThis,'fcitx',{
            configurable:true,get(){return engine;},set(value){
              engine=value;
              if(typeof value.enable==='function'){
                const original=value.enable;
                value.enable=function(...args){
                  const fs=value.Module.FS;
                  fs.mkdirTree('/home/web_user/.config/fcitx5');
                  fs.writeFile('/home/web_user/.config/fcitx5/config',
                    '[Behavior]\\nAutoSavePeriod=1\\n');
                  return original.apply(this,args);
                };
              }
            }
          });
        })()''')
    page.on('pageerror',lambda error:print('PAGE_ERROR',str(error),flush=True))
    page.goto('https://fcitx-contrib.github.io/online/',wait_until='domcontentloaded',timeout=60000)
    page.wait_for_function('() => Boolean(window.fcitx && window.fcitx.getAllInputMethods)',timeout=60000)
    page.evaluate('''async () => { const m=await import('./wasm/Fcitx5.js'); await m.fcitxReady; }''')
    page.wait_for_function('document.querySelector("textarea")',timeout=30000)
    page.route('**/benchmark-plugin.zip',lambda route:route.fulfill(body=plugin.read_bytes(),content_type='application/zip'))
    print('INSTALL',page.evaluate('''async () => fcitx.installPlugin(await (await fetch('./benchmark-plugin.zip')).arrayBuffer())'''),flush=True)
    info=page.evaluate('''async () => ({ims:await fcitx.getAllInputMethods(),
        installed:await fcitx.getInstalledPlugins(),current:await fcitx.currentInputMethod(),
        keys:Object.keys(fcitx)})''')
    print('INPUT_METHODS',[i for i in info['ims'] if not i['name'].startswith('keyboard-')],flush=True)
    (OUT/'browser-state.json').write_text(json.dumps(info,ensure_ascii=False,indent=2),encoding='utf-8')
    print(page.locator('body').inner_text()[:5000],flush=True)
    page.evaluate("() => fcitx.setCurrentInputMethod('pinyin')")
    config=page.evaluate("() => fcitx.getConfig('fcitx://config/inputmethod/pinyin')")
    (OUT/'pinyin-config.json').write_text(json.dumps(config,ensure_ascii=False,indent=2),encoding='utf-8')
    print('CONFIG captured',flush=True)
    page.locator('textarea').focus()
    if '--contracts' in sys.argv:
        from test_mature_session import run_contracts
        run_contracts(page, OUT)
        browser.close()
        sys.exit(0)
    rows=[]
    for raw in ['zhinengjiuzheng','buzhaojigaidaima','biijaoqiang','bijiaoqiang','appshang']:
        page.keyboard.press('Escape')
        page.keyboard.type(raw,delay=5)
        text=page.locator('body').inner_text()
        rows.append(dict(raw=raw,body=text))
        print(raw,text[-1800:],flush=True)
    (OUT/'browser-cases.json').write_text(json.dumps(rows,ensure_ascii=False,indent=2),encoding='utf-8')
    cases=[]
    root=Path(__file__).resolve().parents[1]
    for name in ['model_eval_cases.json','model_eval_holdout.json']:
        cases += [c for c in json.loads((root/'data'/name).read_text(encoding='utf-8')) if not c['context']]
    for raw in ['zhinengjiuzheng','buzhaojigaidaima','biijaoqiang','appshang']:
        cases.append(dict(id='review-'+raw,pinyin=raw,expected={
            'zhinengjiuzheng':['智能纠正','只能纠正'],
            'buzhaojigaidaima':['不着急改代码'],
            'biijaoqiang':['比较强'],'appshang':['app上']}[raw]))
    matrix=[]
    for correction in ['None','QWERTY']:
        page.keyboard.press('Escape')
        page.evaluate('''mode => fcitx.setConfig('fcitx://config/inputmethod/pinyin',
            {CloudPinyinEnabled:'False',Learning:'False',Fuzzy:{Correction:mode}})''',correction)
        cfg=page.evaluate("() => fcitx.getConfig('fcitx://config/inputmethod/pinyin')")
        (OUT/('config-'+correction+'.json')).write_text(json.dumps(cfg,ensure_ascii=False,indent=2),encoding='utf-8')
        for case in cases:
            page.keyboard.press('Escape')
            page.locator('textarea').fill('')
            page.keyboard.type(case['pinyin'].replace(' ',''))
            text=page.locator('body').inner_text()
            lines=text.splitlines(); candidates=[]
            for i,line in enumerate(lines[:-1]):
                if line.strip().rstrip('.').isdigit() and line.strip().endswith('.'):
                    candidates.append(lines[i+1])
            row=dict(mode=correction,case=case,candidates=candidates,
                     top1=bool(candidates) and candidates[0] in case['expected'],
                     top5=any(c in case['expected'] for c in candidates[:5]))
            matrix.append(row)
        group=[r for r in matrix if r['mode']==correction and not r['case']['id'].startswith('review-')]
        print('BATCH',correction,len(group),sum(r['top1'] for r in group),sum(r['top5'] for r in group),flush=True)
        print('REVIEWS',[(r['case']['pinyin'],r['candidates'][:3]) for r in matrix if r['mode']==correction and r['case']['id'].startswith('review-')],flush=True)
    (OUT/'browser-matrix.json').write_text(json.dumps(matrix,ensure_ascii=False,indent=2),encoding='utf-8')
    browser.close()

"""Restore the original product entry points in the isolated Rime build."""
import shutil
import xml.etree.ElementTree as ET


def stage(src, main, replace):
    ns = 'http://schemas.android.com/apk/res/android'
    ET.register_namespace('android',ns)
    name = '{'+ns+'}name'
    tree = ET.parse(src/'AndroidManifest.xml')
    app = tree.find('application')
    for node in list(app):
        if node.get(name) in ('co.heyin.xiaozhu.MatureLearningActivity',
                              'co.heyin.xiaozhu.ime.LearningDiagnosticsProvider'):
            app.remove(node)
    ET.SubElement(app,'activity',{name:'co.heyin.xiaozhu.ime.RimePairActivity',
                                  '{'+ns+'}exported':'false'})
    tree.write(main/'AndroidManifest.xml',encoding='utf-8',xml_declaration=True)
    for rel in ('res/xml/method.xml','java/com/doubao/ime/app/ZhuFavoritesClient.java'):
        shutil.copyfile(src/rel,main/rel)
    for item in (src/'assets/ime').iterdir():
        if item.is_file():
            (main/'assets/ime').mkdir(exist_ok=True)
            shutil.copyfile(item,main/'assets/ime'/item.name)
    base=main/'kotlin/co/heyin/xiaozhu'
    home=base/'ImeHomeActivity.kt'
    text=home.read_text('utf8')
    start=text.index('        content.addView(section("跨设备词库"))')
    end=text.index('        setContentView(',start)
    text=text[:start]+'''        content.addView(section("个人词库"))
        content.addView(label("普通输入时自动学习已选词语。密码框和禁止个性化学习的输入框除外。", 14f, muted))
        syncStatus = label("正在读取同步状态…", 14f, muted)
        content.addView(syncStatus)
        content.addView(actionButton("个人词库同步", filled = true) {
            startActivity(Intent(this@ImeHomeActivity,co.heyin.xiaozhu.ime.RimePairActivity::class.java))
        })

''' +text[end:]
    start=text.index('        syncStatus.text = ImeSync.knowledgeStatus')
    end=text.index('        ImeSync.schedule(this)',start)
    text=text[:start]+'''        syncStatus.text = if (ImeSync.hasAccount(this)) "已配对，新学多字词加密同步"
            else "请扫码配对。旧版学习记录保留在本机，不自动上传。"
''' +text[end:]
    home.write_text(text,'utf8')
    sync=base/'ime/ImeSync.kt'
    text=sync.read_text('utf8')
    text=replace(text,'context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).contains("token")',
                 'context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).contains("token") && RimeAccount.hasKey()')
    text=replace(text,'RimeAccount.install(key)','ImeTransferKey.install(key)\n                    RimeAccount.install(key)')
    sync.write_text(text,'utf8')
    account=base/'ime/RimeAccount.kt'
    text=account.read_text('utf8')
    if 'fun hasKey()' not in text:
        text=replace(text,'    private fun key()=',
                     '    fun hasKey() = store().containsAlias(alias)\n    private fun key()=')
        account.write_text(text,'utf8')

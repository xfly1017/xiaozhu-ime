"""Stage the original Android shell without modifying the installed product project."""
from pathlib import Path
import os, shutil, subprocess, sys

here=Path(__file__).resolve().parent
subprocess.run([sys.executable, '-X', 'utf8', here/'rime_baseline.py', '--phone-only'], check=True)
root=here.parent
original=root.parent/'Zhu-IME'
if sys.argv[1:] not in ([],['--candidate']):
    raise SystemExit('Usage: integrate.py [--candidate]')
work=root/'.artifacts'/'rime-candidate'
app=work/'app'
main=app/'src/main'
src=original/'app/src/main'
main.mkdir(parents=True,exist_ok=True)
def read(path):return path.read_text('utf8')
def write(path,text):path.write_text(text,'utf8')
def replace(text,before,after):
    if text.count(before)!=1:raise ValueError(before)
    return text.replace(before,after)

for name in ['settings.gradle.kts','build.gradle.kts','gradle.properties']:
    shutil.copyfile(original/name,work/name)
settings=work/'settings.gradle.kts'
write(settings,read(settings).replace('8.11.1','8.13.2').replace('2.3.21','2.1.0').replace('pluginManagement {','''pluginManagement {
    resolutionStrategy.eachPlugin {
        when(requested.id.id) {
            "com.android.application" -> useModule("com.android.tools.build:gradle:8.13.2")
            "org.jetbrains.kotlin.android" -> useModule("org.jetbrains.kotlin:kotlin-gradle-plugin:2.1.0")
        }
    }'''))
gradle=read(original/'app/build.gradle.kts').replace('core:1.13.1','core:1.17.0')
gradle=gradle[:gradle.index('        externalNativeBuild')]+'    }\n'+gradle[gradle.index('    compileOptions'):]
gradle=replace(gradle,'versionCode = 6','versionCode = 7')
gradle=replace(gradle,'versionName = "1.0.5"','versionName = "1.0.6-rc1"')
write(app/'build.gradle.kts',gradle+'\ndependencies { implementation("com.squareup.okio:okio:3.9.1") }\n')
for name in ['java','kotlin','res','assets/ime-icons']:
    shutil.copytree(src/name,main/name,dirs_exist_ok=True)
shutil.copytree(root/'.artifacts/droid9/assets/dict',main/'assets/dict',dirs_exist_ok=True)
native=main/'jniLibs/arm64-v8a'
native.mkdir(parents=True,exist_ok=True)
shutil.copyfile(root/'.artifacts/droid9/libtrial.so',native/'libtrial.so')
(main/'java/Setup.java').unlink(missing_ok=True)
old=read(here/'Main.java')
service=old[:old.index('    final Handler')]+'''
    public static final ExecutorService worker=Executors.newSingleThreadExecutor();
    public static native byte[] step(int key,String dir,boolean expanded);
    public static native boolean applyWord(String word,String reading,boolean active);
    public static native boolean applyLearned(String word,String reading,boolean active,int strength);
    private co.heyin.xiaozhu.ime.ZhuImeSession session;
    public void onCreate(){super.onCreate(); session=new co.heyin.xiaozhu.ime.ZhuImeSessionImpl(this);}
    public boolean onEvaluateFullscreenMode(){return false;}
    public View onCreateInputView(){return session.onCreateInputView();}
    public void onStartInputView(EditorInfo info,boolean restart){
        super.onStartInputView(info,restart);session.onStartInputView(info,restart);
        co.heyin.xiaozhu.ime.ImeSync.catchUp(this);
    }
    public void onFinishInputView(boolean end){session.onFinishInputView(end);super.onFinishInputView(end);}
    public void onDestroy(){session.onDestroy();super.onDestroy();}
    private static boolean prepared;
    public static void prepare(Context c) throws Exception {
        if(prepared)return;
        prepare(c,c.getFilesDir());
        byte[] result=step(0,c.getFilesDir().getPath(),false);
        if(result.length==0 || result[0]=='!')throw new java.io.IOException("Rime init failed");
        prepared=true;
    }
'''.replace('prepare(Context','prepare(android.content.Context')+old[old.index('    static void prepare('):old.index('    void send(')]+'}\n'
write(main/'java/Main.java',service)
path=main/'kotlin/co/heyin/xiaozhu/ime/ZhuImeSessionImpl.kt'
shutil.copyfile(here/'RimeOutbox.kt',path.with_name('RimeOutbox.kt'))
for component in ('RimeAccount.kt','RimePairActivity.kt','WholeWordScroll.kt'):
    shutil.copyfile(here/component,path.with_name(component))
view=path.with_name('ZhuKeyboardView.kt')
ui=replace(read(view),'candidateScroll = HorizontalScrollView(context).apply {',
           'candidateScroll = WholeWordScroll(context).apply {')
ui=replace(ui,'private val candidateScroll: HorizontalScrollView','private val candidateScroll: WholeWordScroll')
ui=replace(ui,'\n        setOnClickListener { listener?.onAction(ImeKeyAction.Candidate(index)) }',
           '''
        setOnClickListener {
            if (it.parent !== candidateRow || candidateScroll.fullyVisible(it)) listener?.onAction(ImeKeyAction.Candidate(index))
            else if (it.width > candidateScroll.width) listener?.onAction(ImeKeyAction.ExpandCandidates)
        }''')
write(view,ui)
syncpath=path.with_name('ImeSync.kt')
sync=read(syncpath)
sync=replace(sync,'ImeTransferKey.install(key)','RimeAccount.install(key)')
sync=sync[:sync.index('        val matureFailure =')] + '''        RimeAccount.exchange(context) { method, body ->
            call(method, "/ime/sync/v1/rime-learning", token, body)
        }
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .edit().putLong("rimeCheckedAt", System.currentTimeMillis()).commit()
    }

''' + sync[sync.index('    private fun digest('):]
write(syncpath,sync)
s=read(path)
settings=path.parent.parent/'MatureLearningActivity.kt'
page=read(settings)
start=page.index('        root.addView(CheckBox(this).apply {\n            text="本机个性化学习"')
end=page.index('        root.addView(CheckBox(this).apply {\n            text="跨设备词库同步"',start)
write(settings,page[:start]+page[end:])
s=replace(s,'val learn=correctionLearningEnabled && host.getSharedPreferences("ime_sync",Context.MODE_PRIVATE).getBoolean("matureLearningEnabled",true)',
          'val learn=correctionLearningEnabled')
s=s[:s.index('    init {')]+'    init {\n'+s[s.index('        clipboard = host.getSystemService'):]
s=replace(s,'            is ImeKeyAction.PreeditCursor -> {','            is ImeKeyAction.CandidateTouch -> return\n            is ImeKeyAction.PreeditCursor -> {')
if (here/'integrated.kt').exists():
    s=replace(s,'    private fun handle(action: ImeKeyAction) {',read(here/'integrated.kt')+'\n    private fun handle(action: ImeKeyAction) {\n        if (routeNine(action)) return')
    for fn in ['onStartInputView','onFinishInputView','onDestroy']:
        i=s.index('{',s.index('override fun '+fn))+1
        warm='\n        prepareNine()' if fn=='onStartInputView' else ''
        s=s[:i]+'\n        resetNine()'+warm+s[i:]
    s=replace(s,'    private fun render() {','    private fun render() {\n        if (nineActive) { drawNine(); return }')
write(path,s)
from candidate import stage
stage(src,main,replace)
env=dict(os.environ,JAVA_HOME='D:/dev/Android Studio/jbr',ANDROID_HOME='D:/dev/android-sdk')
with (work/'gradle.log').open('w',encoding='utf8') as log:
    result=subprocess.run([original/'gradlew.bat','--offline','--console=plain',':app:packageRelease','-x',':app:lintVitalRelease'],cwd=work,env=env,stdout=log,stderr=subprocess.STDOUT)
if result.returncode:raise SystemExit(result.returncode)
target='FocusIME-1.0.6-rc1-arm64.apk'
delivery=Path(os.environ.get('XIAOZHU_APK_OUTPUT',root.parents[1]/'distribution'))
delivery.mkdir(exist_ok=True)
shutil.copyfile(app/'build/outputs/apk/release/app-release.apk',delivery/target)

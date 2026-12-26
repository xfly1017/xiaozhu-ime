package co.heyin.focusime.prototype;

import android.app.Activity;
import android.os.Bundle;
import android.view.View;
import android.widget.*;
import java.io.*;
import java.util.concurrent.Executors;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.atomic.AtomicLong;

public final class MainActivity extends Activity {
    static { System.loadLibrary("mature_prototype_jni"); }
    static native long create(String dict, String model, String user);
    static native void destroy(long session);
    static native void type(long session, String keys);
    private static native String select(long session, int index, long generation, boolean learn, String user);
    static native void backspace(long session);
    static native void clear(long session);
    static native void mode(long session, boolean nineKey);
    static native String[] snapshot(long session);
    static native String prepare(long session, int index, long generation);
    static native String pending(long session);
    static native void acknowledge(long session, boolean learn, String user);
    static native void confirm(long session, int begin, int end, String spelling, long generation);
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final AtomicLong revision = new AtomicLong();
    private volatile boolean closed;
    private long session;
    private boolean nineKey = true;
    private TextView preedit, status, committed;
    private LinearLayout choices, controls;
    private EditText letters;
    private CheckBox learning;
    private String user;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this); root.setOrientation(LinearLayout.VERTICAL); root.setPadding(24,48,24,24);
        setContentView(root);
        TextView title = new TextView(this); title.setText("统一内核试写 · 独立测试"); title.setTextSize(22); root.addView(title);
        TextView note = new TextView(this); note.setText("学习只保存在本测试应用，不影响现用输入法。先试九键，也可切换全拼对照。"); root.addView(note);
        LinearLayout hostActions=new LinearLayout(this);root.addView(hostActions);
        addButton(hostActions,"跨应用测试",()->startActivity(new android.content.Intent(this,EditorTestActivity.class)));
        addButton(hostActions,"启用测试键盘",()->startActivity(new android.content.Intent(android.provider.Settings.ACTION_INPUT_METHOD_SETTINGS)));
        committed = new TextView(this); committed.setTextSize(22); committed.setMinHeight(80); root.addView(committed);
        preedit = new TextView(this); preedit.setTextSize(24); preedit.setMinHeight(64); root.addView(preedit);
        status = new TextView(this); status.setText("正在加载词库，请稍候…"); root.addView(status);
        ProgressBar loading=new ProgressBar(this); root.addView(loading,new LinearLayout.LayoutParams(64,64));
        ScrollView scroll = new ScrollView(this); choices = new LinearLayout(this); choices.setOrientation(LinearLayout.VERTICAL); scroll.addView(choices);
        root.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        learning = new CheckBox(this); learning.setText("记住本测试应用的选词"); learning.setChecked(true); root.addView(learning);
        controls = new LinearLayout(this); controls.setOrientation(LinearLayout.VERTICAL); root.addView(controls);
        String[] labels={"2 ABC","3 DEF","4 GHI","5 JKL","6 MNO","7 PQRS","8 TUV","9 WXYZ"};
        for(int row=0;row<3;row++) {
            LinearLayout line=new LinearLayout(this); controls.addView(line);
            for(int col=0;col<3;col++) { int index=row*3+col; if(index>=labels.length)break;
                String key=Integer.toString(index+2); addButton(line,labels[index],()->queue(()->type(session,key))); }
        }
        letters=new EditText(this); letters.setHint("全拼字母或已确认音节，如 shi'xiong"); letters.setSingleLine(true); letters.setVisibility(View.GONE); controls.addView(letters);
        Button send=new Button(this); send.setText("追加这些音节"); send.setVisibility(View.GONE); controls.addView(send);
        send.setOnClickListener(v->{String value=letters.getText().toString(); letters.setText(""); queue(()->type(session,value));});
        LinearLayout actions=new LinearLayout(this); controls.addView(actions);
        addButton(actions,"删除 / 撤销",()->queue(()->backspace(session)));
        addButton(actions,"清空组合",()->queue(()->clear(session)));
        Button toggle=new Button(this); toggle.setText("清空并切换全拼"); root.addView(toggle);
        toggle.setOnClickListener(v->{nineKey=!nineKey; boolean target=nineKey;
            letters.setVisibility(target?View.GONE:View.VISIBLE); send.setVisibility(target?View.GONE:View.VISIBLE);
            toggle.setText(target?"清空并切换全拼":"清空并切换九键"); queue(()->{clear(session);mode(session,target);});});
        enable(root,false);
        user=new File(getFilesDir(),"learning").getAbsolutePath();
        worker.execute(()->{try {
            File dict=copy("sc.dict"), model=copy("zh_CN.lm");
            session=create(dict.getAbsolutePath(),model.getAbsolutePath(),user);
            if(session==0)throw new IllegalStateException("无法创建内核");
            mode(session,true);
            runOnUiThread(()->{if(!closed){enable(root,true);loading.setVisibility(View.GONE);status.setText("已就绪，请输入");}});
        }catch(Exception error){showError(error);}});
    }
    private void enable(View view,boolean enabled){view.setEnabled(enabled);if(view instanceof android.view.ViewGroup){android.view.ViewGroup group=(android.view.ViewGroup)view;for(int i=0;i<group.getChildCount();i++)enable(group.getChildAt(i),enabled);}}
    private void addButton(LinearLayout parent,String label,Runnable action){Button button=new Button(this);button.setText(label);parent.addView(button,new LinearLayout.LayoutParams(0,-2,1));button.setOnClickListener(v->action.run());}
    private File copy(String name)throws IOException {File target=new File(getFilesDir(),name);if(!target.exists()){File temporary=new File(getFilesDir(),name+".tmp");try(InputStream input=getAssets().open(name);OutputStream output=new FileOutputStream(temporary)){byte[] bytes=new byte[65536];int n;while((n=input.read(bytes))!=-1)output.write(bytes,0,n);}if(!temporary.renameTo(target))throw new IOException("词库保存失败");}return target;}
    private void queue(Runnable action){long version=revision.incrementAndGet();worker.execute(()->{if(closed||session==0)return;try{action.run();String[] state=snapshot(session);runOnUiThread(()->{if(!closed&&version==revision.get())render(state);});}catch(Exception error){showError(error);}});}
    private void render(String[] state){preedit.setText(state[1]);status.setText(state[0].isEmpty()?"已就绪":"点击候选选词；删除可撤销分段选择");choices.removeAllViews();long generation=Long.parseLong(state[3]);
        for(int i=4;i+3<state.length;i+=4){int index=Integer.parseInt(state[i]);String word=state[i+1];if(word.matches(".*[a-zA-Z0-9].*")||word.codePoints().noneMatch(c->Character.UnicodeScript.of(c)==Character.UnicodeScript.HAN))continue;
            Button button=new Button(this);button.setText(word);choices.addView(button);
            button.setOnClickListener(v->{boolean learn=learning.isChecked();queue(()->{String text=select(session,index,generation,learn,user);if(!text.isEmpty())runOnUiThread(()->{if(!closed)committed.append(text);});});});}}
    private void showError(Exception error){runOnUiThread(()->{if(!closed)status.setText("操作未完成："+error.getMessage());});}
    @Override public void onDestroy(){closed=true;revision.incrementAndGet();worker.execute(()->{if(session!=0){destroy(session);session=0;}});worker.shutdown();super.onDestroy();}
}

package co.heyin.focusime.prototype;

import android.inputmethodservice.InputMethodService;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.*;
import android.view.inputmethod.*;
import android.widget.*;
import java.io.*;
import java.util.concurrent.*;

/** Isolated host adapter: the worker decodes; only the main thread touches InputConnection. */
public final class PrototypeImeService extends InputMethodService {
    private final ExecutorService worker=Executors.newSingleThreadExecutor();
    private final Handler main=new Handler(Looper.getMainLooper());
    private volatile long epoch;
    private volatile boolean closed;
    private long session;
    private boolean ready, awaitingCommit, allowed;
    private volatile InputConnection connection;
    private TextView preedit,status;
    private LinearLayout root,choices,phonetics;
    private CheckBox learning;
    private String user;
    private String[] visible;
    private long revision;
    private String pendingText;
    private boolean compositionEnded,readbackMatches;
    private long pendingEpoch;
    private InputConnection pendingConnection;
    private boolean pendingLearning;
    private boolean touching;
    private Runnable deferredRender;
    private int dp(int value){return Math.round(value*getResources().getDisplayMetrics().density);}

    @Override public void onCreate(){super.onCreate();user=new File(getFilesDir(),"ime-learning").getAbsolutePath();worker.execute(()->{try{
        File dict=copy("sc.dict"),model=copy("zh_CN.lm");session=MainActivity.create(dict.getAbsolutePath(),model.getAbsolutePath(),user);
        MainActivity.mode(session,true);main.post(()->{if(!closed){ready=true;if(root!=null){enable(root,true);status.setText("已就绪");}}});
    }catch(Exception error){error(error);}});}
    @Override public View onCreateInputView(){
        root=new LinearLayout(this){@Override public boolean dispatchTouchEvent(MotionEvent event){if(event.getActionMasked()==MotionEvent.ACTION_DOWN)touching=true;boolean result=super.dispatchTouchEvent(event);if(event.getActionMasked()==MotionEvent.ACTION_UP||event.getActionMasked()==MotionEvent.ACTION_CANCEL){touching=false;Runnable pending=deferredRender;deferredRender=null;if(pending!=null)pending.run();}return result;}};root.setOrientation(LinearLayout.VERTICAL);root.setPadding(dp(4),dp(4),dp(4),dp(4));
        preedit=new TextView(this);preedit.setContentDescription("测试预编辑");preedit.setTextSize(20);root.addView(preedit,new LinearLayout.LayoutParams(-1,dp(36)));
        status=new TextView(this);status.setContentDescription("测试状态");status.setTextSize(11);status.setText(ready?"已就绪":"正在加载词库…");root.addView(status,new LinearLayout.LayoutParams(-1,dp(24)));
        HorizontalScrollView scroll=new HorizontalScrollView(this);choices=new LinearLayout(this);scroll.addView(choices);root.addView(scroll,new LinearLayout.LayoutParams(-1,dp(50)));
        HorizontalScrollView syllables=new HorizontalScrollView(this);phonetics=new LinearLayout(this);syllables.addView(phonetics);root.addView(syllables,new LinearLayout.LayoutParams(-1,dp(40)));
        String[] labels={"2 ABC","3 DEF","4 GHI","5 JKL","6 MNO","7 PQRS","8 TUV","9 WXYZ"};
        for(int r=0;r<3;r++){LinearLayout line=new LinearLayout(this);root.addView(line,new LinearLayout.LayoutParams(-1,dp(48)));
            for(int c=0;c<3;c++){int i=r*3+c;if(i>=8)break;String key=Integer.toString(i+2);button(line,labels[i],()->act(()->MainActivity.type(session,key)));}}
        LinearLayout actions=new LinearLayout(this);root.addView(actions,new LinearLayout.LayoutParams(-1,dp(48)));
        button(actions,"删除 / 撤销",()->{if(visible!=null&&visible[0].isEmpty()){InputConnection ic=connection;if(ic!=null&&!ic.deleteSurroundingTextInCodePoints(1,0)){ic.sendKeyEvent(new KeyEvent(0,KeyEvent.KEYCODE_DEL));ic.sendKeyEvent(new KeyEvent(1,KeyEvent.KEYCODE_DEL));}}else act(()->MainActivity.backspace(session));});
        button(actions,"上屏 / 重试",()->{if(visible==null)return;select(-1,Long.parseLong(visible[3]));});
        button(actions,"清空组合",()->{pendingText=null;awaitingCommit=false;InputConnection ic=connection;if(ic!=null&&visible!=null&&!visible[0].isEmpty())ic.setComposingText("",1);act(()->MainActivity.clear(session));});
        LinearLayout footer=new LinearLayout(this);root.addView(footer,new LinearLayout.LayoutParams(-1,dp(48)));
        learning=new CheckBox(this);learning.setText("学习");learning.setChecked(true);footer.addView(learning,new LinearLayout.LayoutParams(0,-1,1));
        button(footer,"切换输入法",()->((InputMethodManager)getSystemService(INPUT_METHOD_SERVICE)).showInputMethodPicker());
        enable(root,ready);return root;
    }
    @Override public void onStartInput(EditorInfo info,boolean restarting){super.onStartInput(info,restarting);epoch++;revision++;awaitingCommit=false;pendingText=null;touching=false;deferredRender=null;connection=getCurrentInputConnection();
        allowed=LearningPolicy.allows(info.inputType,info.imeOptions);
        visible=null;long current=epoch;worker.execute(()->{if(session!=0){MainActivity.clear(session);String[] state=MainActivity.snapshot(session);main.post(()->{if(current==epoch&&root!=null)render(state);});}});
    }
    @Override public void onFinishInput(){epoch++;revision++;connection=null;visible=null;awaitingCommit=false;pendingText=null;touching=false;deferredRender=null;if(!closed)worker.execute(()->{if(session!=0)MainActivity.clear(session);});super.onFinishInput();}
    @Override public void onFinishInputView(boolean finishing){epoch++;revision++;connection=null;visible=null;awaitingCommit=false;pendingText=null;touching=false;deferredRender=null;if(!closed)worker.execute(()->{if(session!=0)MainActivity.clear(session);});super.onFinishInputView(finishing);}
    @Override public void onStartInputView(EditorInfo info,boolean restarting){super.onStartInputView(info,restarting);connection=getCurrentInputConnection();act(()->{});}
    private void act(Runnable mutation){if(!ready||closed||awaitingCommit)return;long current=epoch,version=++revision;InputConnection ic=connection;
        worker.execute(()->{if(current!=epoch||session==0)return;try{mutation.run();String[] state=MainActivity.snapshot(session);main.post(()->{if(current==epoch&&version==revision&&ic==connection&&root!=null){render(state);if(ic!=null){if(state[0].isEmpty())ic.finishComposingText();else ic.setComposingText(state[1],1);}}});}catch(Exception error){error(error);}});}
    private void select(int index,long generation){if(!ready||awaitingCommit||connection==null)return;long current=epoch;InputConnection ic=connection;boolean learn=allowed&&learning.isChecked();awaitingCommit=true;
        worker.execute(()->{if(current!=epoch||session==0)return;try{String text=index<0?MainActivity.pending(session):MainActivity.prepare(session,index,generation);
            if(text.isEmpty()&&index<0){String[] state=MainActivity.snapshot(session);for(int i=4;i+3<state.length;i+=4){if(Integer.parseInt(state[i])>=0&&!state[i+1].matches(".*[a-zA-Z0-9].*")){text=MainActivity.prepare(session,Integer.parseInt(state[i]),Long.parseLong(state[3]));break;}}}
            String committed=text;String[] state=MainActivity.snapshot(session);
            main.post(()->{if(current!=epoch||ic!=connection)return;
                if(committed.isEmpty()){awaitingCommit=false;render(state);ic.setComposingText(state[1],1);return;}
                pendingText=committed;pendingEpoch=current;pendingConnection=ic;pendingLearning=learn;compositionEnded=false;readbackMatches=false;
                boolean dispatched=ic.commitText(committed,1);
                if(!dispatched){pendingText=null;awaitingCommit=false;render(state);status.setText("上屏未成功，组合已保留，可重试");return;}
                if(!allowed){finishCommit(current,ic,false);return;}
                worker.execute(()->{
                    if(current!=epoch||ic!=connection)return;
                    CharSequence response=null;try{response=ic.getTextBeforeCursor(committed.length(),0);}catch(RuntimeException ignored){}
                    final CharSequence actual=response;
                    boolean matches=actual!=null&&committed.contentEquals(actual);
                    main.post(()->{if(current!=epoch||ic!=connection||pendingText==null)return;
                        readbackMatches=matches;
                        if(matches&&compositionEnded)finishCommit(current,ic,pendingLearning);
                        else if(actual!=null&&!matches){pendingText=null;awaitingCommit=false;render(state);status.setText("上屏未成功或内容不符，组合已保留；重试前检查输入框");}
                    });
                });
                main.postDelayed(()->{if(current==epoch&&ic==connection&&pendingText!=null&&awaitingCommit)status.setText("尚未确认上屏，请检查输入框；不记录学习");},500);
            });
        }catch(Exception error){main.post(()->{if(current==epoch)awaitingCommit=false;});error(error);}});
    }
    @Override public void onUpdateSelection(int oldStart,int oldEnd,int start,int end,int candidatesStart,int candidatesEnd){
        super.onUpdateSelection(oldStart,oldEnd,start,end,candidatesStart,candidatesEnd);
        if(pendingText!=null&&pendingEpoch==epoch&&pendingConnection==connection&&candidatesStart<0&&candidatesEnd<0){compositionEnded=true;if(readbackMatches)finishCommit(epoch,connection,pendingLearning);}
    }
    private void finishCommit(long current,InputConnection ic,boolean learn){
        pendingText=null;
        worker.execute(()->{if(current!=epoch||session==0)return;String failure=null;try{MainActivity.acknowledge(session,learn,user);}catch(Exception error){failure=error.getMessage();}String[] updated=MainActivity.snapshot(session);final String saveFailure=failure;main.post(()->{if(current==epoch&&ic==connection){awaitingCommit=false;render(updated);if(saveFailure!=null)status.setText("文字已上屏，但学习保存未完成");}});});
    }
    private void render(String[] state){if(touching){long current=epoch;deferredRender=()->{if(current==epoch)render(state);};return;}visible=state;preedit.setText(state[1]);status.setText(state[0].isEmpty()?"已就绪":allowed?"选择候选或下方音节；删除优先撤销":"此输入框不记录学习");choices.removeAllViews();phonetics.removeAllViews();long generation=Long.parseLong(state[3]);int groups=0;
        for(int i=4;i+3<state.length;i+=4){int index=Integer.parseInt(state[i]);String word=state[i+1];
            if(index<0){for(String row:state[i+2].split("\n")){String[] fields=row.split("\t");if(fields.length!=4)continue;long g=Long.parseLong(fields[0]);int begin=Integer.parseInt(fields[1]),end=Integer.parseInt(fields[2]);String spelling=fields[3];Button option=new Button(this);option.setText(spelling);option.setContentDescription("确认音节 "+spelling);option.setTextSize(12);phonetics.addView(option,new LinearLayout.LayoutParams(-2,-1));option.setOnClickListener(v->act(()->MainActivity.confirm(session,begin,end,spelling,g)));}continue;}
            if(word.matches(".*[a-zA-Z0-9].*")||word.codePoints().noneMatch(c->Character.UnicodeScript.of(c)==Character.UnicodeScript.HAN))continue;if(word.codePointCount(0,word.length())>1&&++groups>6)continue;Button b=new Button(this);b.setText(word);b.setContentDescription("候选 "+word);choices.addView(b,new LinearLayout.LayoutParams(-2,-1));b.setOnClickListener(v->select(index,generation));}}
    private void error(Exception error){main.post(()->{if(!closed&&status!=null)status.setText("操作未完成："+error.getMessage());});}
    private void enable(View view,boolean enabled){view.setEnabled(enabled);if(view instanceof ViewGroup){ViewGroup g=(ViewGroup)view;for(int i=0;i<g.getChildCount();i++)enable(g.getChildAt(i),enabled);}}
    private void button(LinearLayout line,String label,Runnable action){Button button=new Button(this);button.setText(label);button.setTextSize(13);line.addView(button,new LinearLayout.LayoutParams(0,-1,1));button.setOnClickListener(v->action.run());}
    private File copy(String name)throws IOException{File file=new File(getFilesDir(),name);if(!file.exists()){File temporary=new File(getFilesDir(),name+".ime-tmp");try(InputStream input=getAssets().open(name);OutputStream output=new FileOutputStream(temporary)){byte[] data=new byte[65536];int n;while((n=input.read(data))!=-1)output.write(data,0,n);}if(!temporary.renameTo(file))throw new IOException("词库保存失败");}return file;}
    @Override protected void dump(FileDescriptor fd,PrintWriter writer,String[] args){
        if(java.util.Arrays.asList(args).contains("--prototype-ui")){
            StringBuilder xml=new StringBuilder();CountDownLatch done=new CountDownLatch(1);
            Runnable collect=()->{try{EditorInfo editor=getCurrentInputEditorInfo();if((getApplicationInfo().flags&android.content.pm.ApplicationInfo.FLAG_DEBUGGABLE)!=0&&editor!=null&&getPackageName().equals(editor.packageName)&&root!=null){xml.append("<hierarchy>");dumpView(root,xml);xml.append("</hierarchy>");}}finally{done.countDown();}};
            if(Looper.myLooper()==Looper.getMainLooper())collect.run();else{main.post(collect);try{done.await(2,TimeUnit.SECONDS);}catch(InterruptedException ignored){Thread.currentThread().interrupt();}}
            writer.println(xml);return;
        }
        writer.println("Prototype IME: use the controlled test host for UI inspection.");
    }
    private void dumpView(View view,StringBuilder xml){
        android.graphics.Rect bounds=new android.graphics.Rect();if(!view.getGlobalVisibleRect(bounds))return;
        int[] screen=new int[2],window=new int[2];view.getLocationOnScreen(screen);view.getLocationInWindow(window);bounds.offset(screen[0]-window[0],screen[1]-window[1]);
        String text=view instanceof TextView?((TextView)view).getText().toString():"";
        String description=view.getContentDescription()==null?"":view.getContentDescription().toString();
        xml.append("<node package=\"").append(getPackageName()).append("\" text=\"").append(android.text.TextUtils.htmlEncode(text)).append("\" content-desc=\"").append(android.text.TextUtils.htmlEncode(description)).append("\" clickable=\"").append(view.isClickable()).append("\" enabled=\"").append(view.isEnabled()).append("\" bounds=\"[").append(bounds.left).append(',').append(bounds.top).append("][").append(bounds.right).append(',').append(bounds.bottom).append("]\">");
        if(view instanceof ViewGroup){ViewGroup group=(ViewGroup)view;for(int i=0;i<group.getChildCount();i++)dumpView(group.getChildAt(i),xml);}
        xml.append("</node>");
    }
    @Override public void onDestroy(){closed=true;epoch++;worker.execute(()->{if(session!=0){MainActivity.destroy(session);session=0;}});worker.shutdown();super.onDestroy();}
}

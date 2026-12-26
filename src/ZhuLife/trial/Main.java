package co.heyin.trial;
import android.inputmethodservice.InputMethodService;
import android.view.inputmethod.*;
import android.os.Handler;
import android.text.InputType;
import android.view.*;
import android.widget.*;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import java.io.*;
import java.util.concurrent.*;
import java.nio.charset.StandardCharsets;

public class Main extends InputMethodService {
    final Handler ui=new Handler(android.os.Looper.getMainLooper());
    int epoch;
    boolean blocked;
    boolean learn;
    static final ExecutorService worker=Executors.newSingleThreadExecutor();
    static native byte[] step(int key,String dir,boolean expanded);
    TextView status;
    LinearLayout syllables, page, pad, modes;
    HorizontalScrollView scroll;
    int mode;
    boolean shifted,numeric;
    ListView list;
    Rows rows;
    Button more;
    boolean full;
    String[] state;
    boolean busy,ready;
    final java.util.ArrayDeque<Integer> pending=new java.util.ArrayDeque<>();
    int dp(int n){return Math.round(n*getResources().getDisplayMetrics().density);}
    GradientDrawable face(int color){
        GradientDrawable shape=new GradientDrawable();
        shape.setCornerRadius(dp(7));shape.setColor(color);return shape;
    }
    void style(Button b,boolean function){
        StateListDrawable states=new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_pressed},face(0xff96cba1));
        states.addState(new int[]{},face(function?0xffcfd2d9:0xfffcfcfc));
        b.setBackground(new android.graphics.drawable.InsetDrawable(states,dp(2)));
        b.setTextColor(0xff151716);
    }
    LinearLayout row(){
        LinearLayout r=new LinearLayout(this);
        r.setOrientation(LinearLayout.HORIZONTAL);
        return r;
    }
    TextView label(int size,int color){
        TextView v=new TextView(this);
        v.setTextSize(size); v.setTextColor(color); v.setPadding(dp(8),dp(4),dp(8),dp(4));
        page.addView(v); return v;
    }
    void button(LinearLayout r,String title,int key,boolean equal){
        Button v=new Button(this);
        v.setTextSize(17); v.setAllCaps(false); v.setText(title);
        v.setTextColor(0xff123d39); v.setMinWidth(0); v.setMinimumWidth(0);
        v.setPadding(dp(7),0,dp(7),0);
        style(v,key<2 || key==11);
        v.setOnClickListener(x->send(key));
        r.addView(v,new LinearLayout.LayoutParams(equal?0:-2,dp(51),equal?1:0));
    }
    public boolean onEvaluateFullscreenMode(){return false;}
    public View onCreateInputView(){
        LinearLayout container=row();
        page=row(); page.setOrientation(LinearLayout.VERTICAL);
        page.setBackgroundColor(0xffe2e3e8);
        container.addView(page,-1,Math.min(dp(475),getResources().getDisplayMetrics().heightPixels*3/4));
        status=label(15,0xff18665b); status.setSingleLine();
        scroll=new HorizontalScrollView(this);
        syllables=row(); scroll.addView(syllables); page.addView(scroll,-1,dp(52));
        LinearLayout bar=row();
        more=new Button(this);more.setText("展开");
        more.setOnClickListener(v->send(20));more.setVisibility(View.GONE);
        bar.addView(more,-2,dp(40));
        Button change=new Button(this);change.setText("切换输入法");
        change.setOnClickListener(v->getSystemService(InputMethodManager.class).showInputMethodPicker());
        bar.addView(change,-2,dp(40)); page.addView(bar);
        list=new ListView(this);list.setDivider(null);rows=new Rows();list.setAdapter(rows);
        page.addView(list,new LinearLayout.LayoutParams(-1,0,1));
        modes=row();page.addView(modes);
        pad=row();pad.setOrientation(LinearLayout.VERTICAL);page.addView(pad);
        return container;
    }
    void action(LinearLayout line,String text,Runnable task){
        Button b=new Button(this);
        b.setAllCaps(false);b.setText(text);b.setTextSize(16);
        b.setMinWidth(0);b.setMinimumWidth(0);b.setPadding(0,0,0,0);
        b.setTextColor(0xff114c45);
        style(b,text.length()>1);
        b.setOnClickListener(v->task.run());
        line.addView(b,new LinearLayout.LayoutParams(0,dp(46),1));
    }
    void direct(String text){
        InputConnection c=getCurrentInputConnection();
        if(!blocked && c!=null)c.commitText(text,1);
    }
    void layout(int next){
        if(blocked)return;
        if(busy || (state!=null && !state[2].isEmpty())){
            status.setText("请先选词或清空拼音，再切换");
            return;
        }
        mode=next;
        pad.removeAllViews();modes.removeAllViews();
        String[] names={"中文","ABC","123","符号"};
        for(int j=0;j<names.length;j++){
            final int k=j;
            if(!numeric || k==2)action(modes,k==mode?"· "+names[k]+" ·":names[k],()->layout(k));
        }
        scroll.setVisibility(mode==0?View.VISIBLE:View.GONE);
        single.setVisibility(mode==0?View.VISIBLE:View.GONE);
        list.setVisibility(mode==0?View.VISIBLE:View.GONE);
        status.setText("小住九键  ·  "+names[mode]);
        if(mode!=0){
            String[] lines=mode==1?new String[]{"qwertyuiop","asdfghjkl","zxcvbnm"}:
                mode==2?new String[]{"123","456","789","-0."}:
                new String[]{"，。？！；：、","（）《》“”…","@#%&*+=_","/?!:,.~-"};
            for(String letters:lines){
                LinearLayout line=row();pad.addView(line);
                for(char ch:letters.toCharArray()){
                    String text=String.valueOf(shifted?Character.toUpperCase(ch):ch);
                    action(line,text,()->direct(text));
                }
            }
            LinearLayout line=row();pad.addView(line);
            if(mode==1)action(line,shifted?"小写":"大写",()->{shifted=!shifted;layout(1);});
            if(!numeric)action(line,"空格",()->direct(" "));
            action(line,"退格",()->sendDownUpKeyEvents(KeyEvent.KEYCODE_DEL));
            action(line,"回车",this::enter);
            return;
        }
        String[] titles={"清空","2 abc","3 def","4 ghi","5 jkl","6 mno","7 pqrs","8 tuv","9 wxyz"};
        for(int i=0;i<9;i+=3){
            LinearLayout r=row(); pad.addView(r);
            for(int k=i;k<i+3;k++)button(r,titles[k],k==0?0:k+1,true);
        }
        LinearLayout r=row(); pad.addView(r);
        button(r,"，",10,true);button(r,"空格",11,true);button(r,"。",12,true);button(r,"退格",1,true);
        action(r,"回车",this::enter);
    }
    void enter(){
        if(blocked || busy)return;
        if(state!=null && !state[2].isEmpty()){
            if(getCurrentInputConnection()!=null && getCurrentInputConnection().commitText(state[1]+state[2],1))send(0);
        }else if(!sendDefaultEditorAction(true))sendDownUpKeyEvents(KeyEvent.KEYCODE_ENTER);
    }
    public void onFinishInputView(boolean finishing){
        epoch++;pending.clear();busy=false;state=null;
        super.onFinishInputView(finishing);
    }
    public void onStartInputView(EditorInfo info,boolean restarting){
        super.onStartInputView(info,restarting);
        epoch++;pending.clear();busy=false;state=null;
        rows.clear();more.setVisibility(View.GONE);syllables.removeAllViews();
        int type=info.inputType & InputType.TYPE_MASK_CLASS;
        int variant=info.inputType & InputType.TYPE_MASK_VARIATION;
        numeric=type==InputType.TYPE_CLASS_NUMBER || type==InputType.TYPE_CLASS_PHONE;
        blocked=numeric?type==InputType.TYPE_CLASS_NUMBER && variant==InputType.TYPE_NUMBER_VARIATION_PASSWORD:
            type!=InputType.TYPE_CLASS_TEXT || variant==128 || variant==144 || variant==224;
        shifted=false;
        learn=!blocked && (info.imeOptions & EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING)==0;
        pad.removeAllViews();modes.removeAllViews();
        if(!blocked)layout(numeric?2:0);
        if(numeric && !blocked)return;
        status.setText(blocked?"此输入框请切换输入法":"正在加载九键…");
        send(0);
    }
    void prepare() throws Exception {
        prepare(this,getFilesDir());
    }
    static void prepare(android.content.Context context,File dir) throws Exception {
        System.loadLibrary("trial");
        File build=new File(dir,"build"); build.mkdirs();
        byte[] buf=new byte[65536];
        File marker=new File(build,".full-ve-010");
        boolean refresh=!marker.exists();
        for(String name:context.getAssets().list("dict")){
            File f=new File(build,name);
            if(f.exists() && !(refresh && (name.equals("t9.schema.yaml") || name.equals("t9.prism.bin"))))continue;
            File temp=new File(build,name+".tmp");
            try(InputStream in=context.getAssets().open("dict/"+name);OutputStream out=new FileOutputStream(temp)){
                int n;while((n=in.read(buf))>0)out.write(buf,0,n);
            }
            if(!temp.renameTo(f))throw new IOException(name);
        }
        if(refresh)marker.createNewFile();
    }
    void send(int key){
        if(blocked)return;
        if(busy){if(key<20)pending.add(key);return;}
        InputConnection connection=getCurrentInputConnection();
        if(connection==null)return;
        if(key==1 && state!=null && state[2].isEmpty()){
            sendDownUpKeyEvents(KeyEvent.KEYCODE_DEL);drain();return;
        }
        if(key>=10 && key<=12){
            if(state!=null && state[2].isEmpty())connection.commitText(new String[]{"，"," ","。"}[key-10],1);
            else if(key==11 && state!=null && state.length>5){
                send(1000);return;
            }
            drain();return;
        }
        int generation=epoch;
        boolean expand=key==20;
        busy=true;
        worker.execute(()->{
            try{
                if(!ready){prepare();ready=true;}
                String value=new String(step(Math.max(0,key),getFilesDir().getPath(),expand),StandardCharsets.UTF_8);
                ui.post(()->{
                    if(epoch!=generation)return;
                    busy=false;
                    if(connection!=getCurrentInputConnection()){pending.clear();return;}
                    if(value.startsWith("!")){pending.clear();status.setText(value);return;}
                    state=value.split("\n",-1);
                    full=expand;
                    boolean ok=true;
                    if(!state[0].isEmpty()){
                        ok=connection.commitText(state[0],1);
                        final int ack=ok && learn?21:22;
                        worker.execute(()->step(ack,getFilesDir().getPath(),false));
                    }
                    status.setText(!ok?"未能上屏，请重新输入":state[2].isEmpty()?"小住九键  ·  测试版":state[1]+"  "+state[2]);
                    syllables.removeAllViews();
                    ((View)syllables.getParent()).scrollTo(0,0);
                    int i=100;
                    for(String s:state[3].split(" "))if(!s.isEmpty())button(syllables,s,i++,false);
                    render();
                    drain();
                });
            }catch(Throwable e){ui.post(()->{if(epoch==generation){busy=false;pending.clear();status.setText(e.toString());}});}
        });
    }
    void drain(){if(!pending.isEmpty())send(pending.remove());}
    class Rows extends BaseAdapter {
        final java.util.ArrayList<java.util.ArrayList<Integer>> data=new java.util.ArrayList<>();
        String[] snapshot;
        void clear(){data.clear();snapshot=null;notifyDataSetChanged();}
        public int getCount(){return data.size();}
        public Object getItem(int i){return data.get(i);}
        public long getItemId(int i){return i;}
        public View getView(int pos,View old,ViewGroup parent){
            LinearLayout line=old==null?row():(LinearLayout)old;
            java.util.ArrayList<Integer> indices=data.get(pos);
            while(line.getChildCount()<indices.size())button(line,"",1000,true);
            String[] source=snapshot;
            for(int j=0;j<line.getChildCount();j++){
                Button v=(Button)line.getChildAt(j);
                if(j>=indices.size()){v.setVisibility(View.GONE);continue;}
                int i=indices.get(j);
                String s=source[i];
                v.setVisibility(View.VISIBLE);v.setText(s);
                ((LinearLayout.LayoutParams)v.getLayoutParams()).weight=span(s);
                v.setOnClickListener(x->{if(source==state)send(1000+i-4);});
            }
            return line;
        }
    }
    int span(String s){return Math.min(10,s.codePointCount(0,s.length())+1);}
    void render(){
        if(state==null)return;
        more.setVisibility(!full && state.length>=29?View.VISIBLE:View.GONE);
        rows.data.clear();rows.snapshot=state;
        int left=0;
        for(int i=4;i<state.length-1;i++){
            String s=state[i];
            if(left<span(s)){rows.data.add(new java.util.ArrayList<>());left=10;}
            rows.data.get(rows.data.size()-1).add(i);
            left-=span(s);
        }
        rows.notifyDataSetChanged();list.setSelection(0);
    }
}

package co.heyin.trial;
import android.app.Activity;
import android.widget.*;
import android.view.inputmethod.InputMethodManager;
import android.provider.Settings;
import android.content.Intent;

public class Setup extends Activity {
    public void onCreate(android.os.Bundle state){
        super.onCreate(state);
        LinearLayout page=new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        int pad=(int)(20*getResources().getDisplayMetrics().density);
        page.setPadding(pad,pad,pad,pad);
        TextView title=new TextView(this);
        title.setText("小住九键测试 0.6\n中文 · 英文 · 数字 · 符号");
        title.setTextSize(22);page.addView(title);
        Button settings=new Button(this);settings.setText("1   在系统设置中启用测试键盘");
        settings.setOnClickListener(v->startActivity(new Intent(Settings.ACTION_INPUT_METHOD_SETTINGS)));
        page.addView(settings);
        Button choose=new Button(this);choose.setText("2   选择输入法");
        choose.setOnClickListener(v->getSystemService(InputMethodManager.class).showInputMethodPicker());
        page.addView(choose);
        TextView note=new TextView(this);
        note.setText("普通输入时自动学习已选词语。密码框和禁止个性化学习的输入框除外。");
        page.addView(note);
        EditText field=new EditText(this);field.setHint("在这里试打 94694664");
        field.setSaveEnabled(false);page.addView(field);
        Button check=new Button(this);check.setText("九键自检");page.addView(check);
        check.setOnClickListener(v->{
            check.setEnabled(false);check.setText("自检中…");
            Main.worker.execute(()->{
                try{
                    String result=test();
                    runOnUiThread(()->{check.setText(result);check.setEnabled(true);});
                }catch(Throwable e){runOnUiThread(()->{check.setText("自检失败 "+e);check.setEnabled(true);});}
            });
        });
        setContentView(page);
    }
    String[] call(int key,boolean full){
        String s=new String(Main.step(key,getCacheDir().getPath(),full),java.nio.charset.StandardCharsets.UTF_8);
        if(s.startsWith("!"))throw new IllegalStateException(s);
        return s.split("\n",-1);
    }
    void expect(boolean valid,String stage){if(!valid)throw new IllegalStateException(stage);}
    String raw(String[] rows){return rows[2].split("\t",-1)[0];}
    String preview(String[] rows){return rows[2].split("\t",-1)[1];}
    int pick(String[] s,String word){
        for(int i=4;i<s.length-1;i++)if(word.equals(s[i]))return 1000+i-4;
        throw new IllegalStateException("缺少"+word);
    }
    String test() throws Exception{
        Main.prepare(this,getCacheDir());
        String[] s=call(0,false);
        for(char digit:"94694664".toCharArray())s=call(digit-'0',false);
        int yin=java.util.Arrays.asList(s[3].split(" ")).indexOf("yin");
        expect(yin>=0,"拼音");
        s=call(100+yin,false);
        expect(raw(s).equals("yin'94664") && preview(s).equals("yin zhong") && s[3].contains("zhong"),"续选");
        expect(raw(call(1,false)).equals("94694664"),"撤销拼音");
        s=call(100+yin,false);
        String[] all=call(20,true);
        expect(s.length==29 && all.length>=s.length,"首批");
        for(int i=0;i<s.length-1;i++)expect(s[i].equals(all[i]),"顺序"+i);
        String[] tail=call(pick(all,"殷"),false);
        expect(tail[1].equals("殷") && raw(tail).equals("94664") && preview(tail).equals("zhong"),"尾码");
        s=call(1,true);
        expect(s[1].isEmpty() && raw(s).equals("yin'94664"),"撤销选字");
        tail=call(pick(s,"殷"),false);
        expect(call(pick(tail,"重"),false)[0].equals("殷重"),"组合");
        expect(call(22,false)[0].equals("0"),"禁学");
        long[] times=new long[80];
        int n=0;
        for(int i=0;i<10;i++){
            call(0,false);
            for(char digit:"94694664".toCharArray()){
                long start=System.nanoTime();
                call(digit-'0',false);
                times[n++]=System.nanoTime()-start;
            }
        }
        call(0,false);
        java.util.Arrays.sort(times);
        return String.format(java.util.Locale.ROOT,"自检通过 · 首批 24 / 展开 %d\n解码 P50 %.1f / P95 %.1f ms",
                all.length-5,times[39]/1e6,times[75]/1e6);
    }
}

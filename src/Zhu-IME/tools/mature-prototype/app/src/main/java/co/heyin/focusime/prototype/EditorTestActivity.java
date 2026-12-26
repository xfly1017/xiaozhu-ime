package co.heyin.focusime.prototype;
import android.app.Activity;
import android.os.Bundle;
import android.view.inputmethod.*;
import android.view.View;
import android.widget.*;

/** Controlled InputConnection failure and privacy-scope host, using synthetic text only. */
public final class EditorTestActivity extends Activity {
    private boolean reject;
    private int reads;
    private TextView readStatus;
    @Override public void onCreate(Bundle state){super.onCreate(state);LinearLayout root=new LinearLayout(this);root.setOrientation(1);root.setPadding(20,40,20,0);setContentView(root);
        TextView title=new TextView(this);title.setText("跨应用上屏测试");root.addView(title);
        EditText editor=new EditText(this){@Override public InputConnection onCreateInputConnection(EditorInfo info){InputConnection original=super.onCreateInputConnection(info);if(getIntent().getBooleanExtra("private",false))info.imeOptions|=EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING;return new InputConnectionWrapper(original,false){@Override public boolean commitText(CharSequence text,int position){return !reject&&super.commitText(text,position);}@Override public CharSequence getTextBeforeCursor(int length,int flags){reads++;if(readStatus!=null)readStatus.setText(Integer.toString(reads));return super.getTextBeforeCursor(length,flags);}};}};
        if(getIntent().getBooleanExtra("password",false))editor.setInputType(android.text.InputType.TYPE_CLASS_TEXT|android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD);
        editor.setContentDescription("测试输入框");editor.setHint("仅输入测试文字");editor.setSingleLine(false);root.addView(editor,new LinearLayout.LayoutParams(-1,200));
        readStatus=new TextView(this);readStatus.setContentDescription("测试回读次数");readStatus.setText("0");root.addView(readStatus);
        CheckBox box=new CheckBox(this);box.setText("拒绝上屏（验证组合保留）");root.addView(box);box.setOnCheckedChangeListener((b,value)->reject=value);
        Button focus=new Button(this);focus.setText("打开测试键盘");root.addView(focus);focus.setOnClickListener(v->{editor.requestFocus();((InputMethodManager)getSystemService(INPUT_METHOD_SERVICE)).showSoftInput(editor,InputMethodManager.SHOW_IMPLICIT);});
        editor.requestFocus();
    }
}

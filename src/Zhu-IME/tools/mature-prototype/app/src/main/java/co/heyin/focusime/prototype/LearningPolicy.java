package co.heyin.focusime.prototype;
import android.text.InputType;
import android.view.inputmethod.EditorInfo;

final class LearningPolicy {
    static boolean allows(int inputType,int imeOptions){
        int variation=inputType&InputType.TYPE_MASK_VARIATION,type=inputType&InputType.TYPE_MASK_CLASS;
        boolean password=type==InputType.TYPE_CLASS_TEXT&&(variation==InputType.TYPE_TEXT_VARIATION_PASSWORD||variation==InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD||variation==InputType.TYPE_TEXT_VARIATION_WEB_PASSWORD)||type==InputType.TYPE_CLASS_NUMBER&&variation==InputType.TYPE_NUMBER_VARIATION_PASSWORD;
        return (type==InputType.TYPE_CLASS_TEXT||type==InputType.TYPE_CLASS_NUMBER||type==InputType.TYPE_CLASS_PHONE||type==InputType.TYPE_CLASS_DATETIME)&&!password&&(imeOptions&EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING)==0;
    }
}

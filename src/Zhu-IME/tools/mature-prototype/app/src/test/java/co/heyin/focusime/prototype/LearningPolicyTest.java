package co.heyin.focusime.prototype;
import org.junit.Test;
import static org.junit.Assert.*;
import android.text.InputType;
import android.view.inputmethod.EditorInfo;
public class LearningPolicyTest {
    @Test public void normalTextMayLearn(){assertTrue(LearningPolicy.allows(InputType.TYPE_CLASS_TEXT,0));}
    @Test public void explicitPrivacyDisablesLearning(){assertFalse(LearningPolicy.allows(InputType.TYPE_CLASS_TEXT,EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING));}
    @Test public void passwordVariantsNeverLearn(){
        for(int variation:new int[]{InputType.TYPE_TEXT_VARIATION_PASSWORD,InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD,InputType.TYPE_TEXT_VARIATION_WEB_PASSWORD})assertFalse(LearningPolicy.allows(InputType.TYPE_CLASS_TEXT|variation,0));
    }
    @Test public void numericPasswordNeverLearns(){assertFalse(LearningPolicy.allows(InputType.TYPE_CLASS_NUMBER|InputType.TYPE_NUMBER_VARIATION_PASSWORD,0));}
    @Test public void unknownScopeDoesNotLearn(){assertFalse(LearningPolicy.allows(InputType.TYPE_NULL,0));}
}

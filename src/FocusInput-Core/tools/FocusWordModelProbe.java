import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.lang.reflect.Method;
import java.util.List;
import java.util.zip.ZipFile;

/** Runs only the installed APK's shared JNI core, with empty learning. */
public final class FocusWordModelProbe {
  private static byte[] asset(ZipFile apk, String name) throws Exception {
    try (InputStream in = apk.getInputStream(apk.getEntry("assets/ime/" + name));
         ByteArrayOutputStream out = new ByteArrayOutputStream()) {
      byte[] buffer = new byte[8192];
      for (int read; (read = in.read(buffer)) != -1;) out.write(buffer, 0, read);
      return out.toByteArray();
    }
  }
  public static void main(String[] args) throws Exception {
    try { run(args); }
    catch (Throwable failure) { failure.printStackTrace(System.out); System.exit(1); }
  }
  private static void run(String[] args) throws Exception {
    long started = System.nanoTime();
    Class<?> type = Class.forName("co.heyin.xiaozhu.ime.SharedInputCore");
    Object companion = type.getField("Companion").get(null);
    Object core;
    try (ZipFile apk = new ZipFile(args[0])) {
      Method load = companion.getClass().getMethod("load", byte[].class, byte[].class, byte[].class);
      core = load.invoke(companion, asset(apk, "aosp_pinyin.dict.yaml"),
          asset(apk, "general_pinyin.dict.yaml"), asset(apk, "shared_pinyin.dict.yaml"));
      if (core == null || !((Boolean) type.getMethod("loadContextModel", byte[].class)
          .invoke(core, asset(apk, "word-model.bin")))) throw new AssertionError("model unavailable");
    }
    System.out.println("load_ms=" + (System.nanoTime() - started) / 1000000);
    Method query = type.getMethod("candidates", String.class, int.class, String.class, boolean.class);
    String[][] cases = {
      {"", "juliyoudianyuan", "距离有点远"},
      {"距离", "youdianyuan", "有点远"},
      {"附近", "youdianyuan", "有电源"},
      {"距离", "96834269826", "有点远"},
      {"附近", "96834269826", "有电源"}
    };
    try {
      for (String[] item : cases) {
        long began = System.nanoTime();
        List<?> candidates = (List<?>) query.invoke(core, item[1], 48, item[0], false);
        long micros = (System.nanoTime() - began) / 1000;
        Object first = candidates.get(0);
        String word = (String) first.getClass().getMethod("getWord").invoke(first);
        if (!word.equals(item[2])) throw new AssertionError(item[1] + " expected " + item[2] + " found " + word);
        System.out.println("PASS " + item[0] + "+" + item[1] + "=" + word + " query_us=" + micros);
      }
      System.gc();
      System.out.println("CHECK wangji normal");
      List<?> normal = (List<?>) query.invoke(core, "wangji", 48, "", false);
      boolean action = false, naturalCharacter = false;
      for (Object candidate : normal) {
        if ("逐字选".equals(candidate.getClass().getMethod("getLabel").invoke(candidate))) action = true;
        if ("王".equals(candidate.getClass().getMethod("getWord").invoke(candidate)) &&
            "ji".equals(candidate.getClass().getMethod("getSuffix").invoke(candidate))) naturalCharacter = true;
      }
      if (action || !naturalCharacter) throw new AssertionError("natural character fallback missing");
      List<?> nineKey = (List<?>) query.invoke(core, "926454", 48, "", false);
      boolean nineKeyCharacter = false;
      int phraseCount = 0;
      for (Object candidate : nineKey) {
        String word = (String) candidate.getClass().getMethod("getWord").invoke(candidate);
        String suffix = (String) candidate.getClass().getMethod("getSuffix").invoke(candidate);
        if (word.codePointCount(0, word.length()) > 1) phraseCount++;
        if ("王".equals(word) && "54".equals(suffix)) nineKeyCharacter = true;
      }
      if (!nineKeyCharacter || phraseCount > 6) throw new AssertionError("nine-key natural fallback missing");
      System.out.println("PASS nine-key natural character fallback; phrase slots=" + phraseCount);
      System.out.println("CHECK wangji characters");
      List<?> characters = (List<?>) query.invoke(core, "wangji", 512, "", true);
      for (Object candidate : characters) {
        if (!"ji".equals(candidate.getClass().getMethod("getSuffix").invoke(candidate)))
          throw new AssertionError("character suffix lost");
      }
      System.out.println("PASS wangji characters=" + characters.size());
      Method backspace = type.getMethod("correctionBackspace", String.class, String.class);
      Method confirm = type.getMethod("confirmCorrection", String.class, String.class);
      for (int i = 0; i < 3; i++) {
        backspace.invoke(core, "meiyuo", "meiyu");
        backspace.invoke(core, "meiyu", "meiy");
        confirm.invoke(core, "meiyou", "没有");
      }
      List<?> corrected = (List<?>) query.invoke(core, "meiyuo", 48, "", false);
      if (!"没有".equals(corrected.get(0).getClass().getMethod("getWord").invoke(corrected.get(0))))
        throw new AssertionError("personal correction missing");
      System.out.println("PASS personal correction after 3 independent confirmations");
      for (int i = 0; i < 3; i++) {
        String code = "chegngong";
        while (code.length() > 3) {
          String after = code.substring(0, code.length() - 1);
          backspace.invoke(core, code, after);
          code = after;
        }
        confirm.invoke(core, "chenggong", "成功");
      }
      List<?> middle = (List<?>) query.invoke(core, "chegngong", 48, "", false);
      boolean success = false;
      for (Object candidate : middle)
        if ("成功〔纠错〕".equals(candidate.getClass().getMethod("getLabel").invoke(candidate))) success = true;
      if (!success) throw new AssertionError("middle syllable correction missing");
      System.out.println("PASS middle syllable correction after 3 independent confirmations");
    } finally { type.getMethod("close").invoke(core); }
  }
}

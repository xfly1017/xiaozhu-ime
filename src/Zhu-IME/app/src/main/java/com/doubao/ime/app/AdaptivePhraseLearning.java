package com.doubao.ime.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;
import co.heyin.xiaozhu.ime.ImeSync;

/** Learns a completed T9 composition after the user confirms it. */
public final class AdaptivePhraseLearning {
    private static final String PREFS = "adaptive_phrases";
    private static final Handler HANDLER = new Handler(Looper.getMainLooper());
    private static String code = "";
    private static final StringBuilder committed = new StringBuilder();
    private static int generation;
    private static boolean sawEmpty;

    private AdaptivePhraseLearning() {}

    public static synchronized void observe(Context context, String input) {
        String raw = input == null ? "" : input.replace(" ", "");
        if (raw.matches("[2-9]+")) {
            generation++;
            if (sawEmpty && committed.length() > 0) finish(context);
            sawEmpty = false;
            if (code.isEmpty()) {
                code = raw;
                committed.setLength(0);
            } else if (raw.length() >= code.length() && raw.startsWith(code)) {
                code = raw;
            }
            return;
        }
        if (!raw.isEmpty()) {
            generation++;
            sawEmpty = false;
            return;
        }
        sawEmpty = true;
        final int snapshot = ++generation;
        HANDLER.postDelayed(() -> {
            synchronized (AdaptivePhraseLearning.class) {
                if (generation != snapshot) return;
                finish(context);
            }
        }, 250);
    }

    public static synchronized void committed(String text) {
        if (!code.isEmpty() && text != null && !text.isEmpty()) committed.append(text);
    }

    public static void selectedWord(Context context, String word) {
        if (word == null || word.codePointCount(0, word.length()) < 2
                || word.codePointCount(0, word.length()) > 32
                || !word.codePoints().anyMatch(c -> c >= 0x3400 && c <= 0x9fff)) return;
        SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        String key = "selected_" + word;
        prefs.edit().putInt(key, Math.min(20, prefs.getInt(key, 0) + 1)).apply();
        ImeSync.INSTANCE.schedule(context);
    }

    public static void selectedCode(Context context, String input, String word) {
        if (input == null || !input.matches("[a-z]{4,64}") || word == null ||
                word.codePointCount(0, word.length()) < 2 ||
                word.codePointCount(0, word.length()) > 32 ||
                !word.codePoints().anyMatch(c -> c >= 0x3400 && c <= 0x9fff)) return;
        SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        String old = prefs.getString("value_" + input, "");
        int count = word.equals(old) ? Math.min(2, prefs.getInt("count_" + input, 0) + 1) : 1;
        prefs.edit().putString("value_" + input, word).putInt("count_" + input, count).apply();
        ImeSync.INSTANCE.schedule(context);
    }

    public static int selectedCount(Context context, String word) {
        return context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .getInt("selected_" + word, 0);
    }

    private static void finish(Context context) {
        if (code.length() >= 4 && committed.length() >= 2 && committed.length() <= 32) {
            String value = committed.toString();
            if (value.codePoints().anyMatch(c -> c >= 0x3400 && c <= 0x9fff)) {
                SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
                String old = prefs.getString("value_" + code, "");
                int count = value.equals(old) ? Math.min(2, prefs.getInt("count_" + code, 0) + 1) : 1;
                prefs.edit().putString("value_" + code, value).putInt("count_" + code, count).apply();
                ImeSync.INSTANCE.schedule(context);
            }
        }
        code = "";
        committed.setLength(0);
        sawEmpty = false;
    }

    public static synchronized void cancel() {
        generation++;
        code = "";
        committed.setLength(0);
        sawEmpty = false;
    }

    public static synchronized void finishInput(Context context) {
        generation++;
        if (sawEmpty && committed.length() > 0) finish(context);
        else cancel();
    }

    public static String preferred(Context context, String input) {
        if (input == null || !input.matches("[2-9]{4,}")) return null;
        SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        return prefs.getInt("count_" + input, 0) >= 1
                ? prefs.getString("value_" + input, null)
                : ImeSync.INSTANCE.preferred(context, input);
    }
}

package com.doubao.ime.app;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/** Resolves the first ambiguous T9 segment while preserving the remaining input. */
public final class T9Candidates {
    public static final class Choice {
        public final String label;
        public final String replacement;
        Choice(String label, String replacement) {
            this.label = label;
            this.replacement = replacement;
        }
    }

    public static List<Choice> resolve(String preedit, List<String> syllables) {
        String raw = preedit.toLowerCase(java.util.Locale.ROOT).replace(" ", "");
        int start = 0;
        while (start < raw.length() && (Character.isLetter(raw.charAt(start)) || raw.charAt(start) == '\'')) start++;
        String head = raw.substring(0, start);
        String digits = raw.substring(start);
        if (!digits.matches("[2-9]+")) return new ArrayList<>();
        Map<String, Choice> choices = new LinkedHashMap<>();
        for (String syllable : syllables) {
            String code = encode(syllable);
            if (digits.startsWith(code)) {
                String tail = digits.substring(code.length());
                choices.put(syllable, new Choice(syllable, head + syllable + (tail.isEmpty() ? "" : "'" + tail)));
            } else if (code.startsWith(digits)) {
                String prefix = syllable.substring(0, digits.length());
                choices.putIfAbsent(prefix, new Choice(prefix, head + prefix));
            }
        }
        String initials = new String[]{"abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz"}
                [digits.charAt(0) - '2'];
        for (char initial : initials.toCharArray()) {
            String label = String.valueOf(initial);
            String tail = digits.substring(1);
            choices.putIfAbsent(label, new Choice(label, head + label + (tail.isEmpty() ? "" : "'" + tail)));
        }
        List<Choice> result = new ArrayList<>(choices.values());
        result.sort(Comparator.comparingInt((Choice c) -> c.label.length()).reversed()
                .thenComparingInt(c -> syllables.contains(c.label) ? 0 : 1).thenComparing(c -> c.label));
        return result;
    }

    /** Resolve the first unconfirmed key group; reopen the final spelling only when none remain. */
    public static List<Choice> resolvePending(String raw, boolean allowLetterCombinations, List<String> syllables) {
        String normalized = raw.toLowerCase(java.util.Locale.ROOT).replace(" ", "");
        int firstDigit = -1;
        for (int i = 0; i < normalized.length(); i++) {
            if (normalized.charAt(i) >= '2' && normalized.charAt(i) <= '9') {
                firstDigit = i;
                break;
            }
        }
        if (firstDigit < 0 && !allowLetterCombinations) return new ArrayList<>();
        int start = firstDigit < 0 ? normalized.lastIndexOf('\'') + 1
                : normalized.lastIndexOf('\'', firstDigit) + 1;
        int end = normalized.indexOf('\'', start);
        if (end < 0) end = normalized.length();
        String head = normalized.substring(0, start);
        String tail = normalized.substring(end);
        String segment = normalized.substring(start, end);
        int letterEnd = 0;
        while (letterEnd < segment.length() && segment.charAt(letterEnd) >= 'a'
                && segment.charAt(letterEnd) <= 'z') letterEnd++;
        if (segment.isEmpty() || !segment.substring(letterEnd).matches("[2-9]*")) return new ArrayList<>();
        String letters = segment.substring(0, letterEnd);
        List<Choice> choices = new ArrayList<>();
        for (Choice choice : resolve(encode(letters) + segment.substring(letterEnd), syllables)) {
            choices.add(new Choice(choice.label, head + choice.replacement + tail));
        }
        String current = "";
        for (String syllable : syllables) {
            if (letters.startsWith(syllable) && syllable.length() > current.length()) current = syllable;
        }
        for (int i = 0; i < choices.size(); i++) {
            if (choices.get(i).label.equals(current)) {
                choices.add(0, choices.remove(i));
                break;
            }
        }
        return choices;
    }

    private static String encode(String text) {
        StringBuilder result = new StringBuilder();
        for (char c : text.toCharArray()) {
            if (c < 'a' || c > 'z') return "!";
            result.append("22233344455566677778889999".charAt(c - 'a'));
        }
        return result.toString();
    }
}

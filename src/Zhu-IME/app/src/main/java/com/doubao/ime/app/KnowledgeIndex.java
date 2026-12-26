package com.doubao.ime.app;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** Local exact spelling lookup, independent of engine candidate positions. */
public final class KnowledgeIndex {
    private final Map<String, List<KnowledgeParser.Entry>> entries = new LinkedHashMap<>();

    public KnowledgeIndex(KnowledgeParser.Result document, Map<String, String> readings) {
        for (KnowledgeParser.Entry entry : document.roots) add(entry, readings);
    }

    private void add(KnowledgeParser.Entry entry, Map<String, String> readings) {
        String spelling = readings.get(entry.name);
        if (spelling == null) {
            StringBuilder out = new StringBuilder();
            for (int offset = 0; offset < entry.name.length();) {
                int point = entry.name.codePointAt(offset);
                String character = new String(Character.toChars(point));
                String reading = readings.get(character);
                if (reading == null) { out.setLength(0); break; }
                out.append(reading);
                offset += Character.charCount(point);
            }
            spelling = out.toString();
        }
        if (!spelling.isEmpty()) entries.computeIfAbsent(normalize(spelling), key -> new ArrayList<>()).add(entry);
        for (KnowledgeParser.Entry child : entry.children) add(child, readings);
    }

    public List<KnowledgeParser.Entry> lookup(String raw) {
        String query = normalize(raw);
        List<KnowledgeParser.Entry> result = new ArrayList<>();
        if (query.isEmpty() || !query.matches("[a-z2-9]+")) return result;
        for (Map.Entry<String, List<KnowledgeParser.Entry>> item : entries.entrySet()) {
            String spelling = item.getKey();
            if (spelling.length() != query.length()) continue;
            boolean matches = true;
            for (int i = 0; i < query.length(); i++) {
                char typed = query.charAt(i), letter = spelling.charAt(i);
                if (typed != letter && !(typed >= '2' && typed <= '9' && letter >= 'a' && letter <= 'z'
                        && typed == "22233344455566677778889999".charAt(letter - 'a'))) {
                    matches = false; break;
                }
            }
            if (matches) result.addAll(item.getValue());
        }
        return result;
    }

    public List<String[]> spellings() {
        List<String[]> result = new ArrayList<>();
        for (Map.Entry<String, List<KnowledgeParser.Entry>> item : entries.entrySet()) {
            for (KnowledgeParser.Entry entry : item.getValue()) {
                result.add(new String[]{entry.name, item.getKey()});
            }
        }
        return result;
    }

    private static String normalize(String value) {
        return value.toLowerCase(Locale.ROOT).replace("'", "").replace(" ", "");
    }

    public static String selectedPrefix(String preedit) {
        int boundary = 0;
        for (int i = 0; i < preedit.length(); i++) {
            if (Character.UnicodeScript.of(preedit.charAt(i)) == Character.UnicodeScript.HAN) boundary = i + 1;
        }
        return preedit.substring(0, boundary).replace(" ", "").replace("'", "");
    }
}

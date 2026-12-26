package com.doubao.ime.app;

import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Deterministic import: uncertain text remains visible for review. */
public final class KnowledgeParser {
    private static final Pattern HEADING = Pattern.compile("^(?:[一二三四五六七八九十]+[、.．]|[（(][一二三四五六七八九十]+[）)])(.+)$");
    private static final Pattern NUMBER = Pattern.compile("^(\\d+(?:\\.\\d+)*)(?:[.．、]\\s*|\\s+)(.+)$");
    private static final Pattern COUNT = Pattern.compile("[（(]([一二三四五六七八九十百零〇\\d]+)种[）)]");

    public static final class Entry {
        public final String name;
        public String definition = "";
        public final List<Entry> children = new ArrayList<>();
        public int expected = -1;
        Entry(String name) { this.name = name; }
        public boolean hasDetails() { return !definition.isBlank() || !children.isEmpty(); }
    }

    public static final class Result {
        public final String original;
        public final List<Entry> roots = new ArrayList<>();
        public final List<String> warnings = new ArrayList<>();
        Result(String original) { this.original = original; }
        public String preview() {
            StringBuilder out = new StringBuilder();
            for (Entry entry : roots) render(entry, 0, out);
            for (String warning : warnings) out.append("\n待核对：").append(warning);
            return out.toString();
        }
    }

    public static Result parse(String text) {
        Result result = new Result(text);
        Entry top = null, group = null, current = null, numberedParent = null, subdivision = null;
        for (String raw : text.replace("\r", "").split("\n")) {
            String line = raw.trim();
            if (line.isEmpty()) continue;
            Matcher heading = HEADING.matcher(line);
            if (heading.matches()) {
                Entry entry = category(heading.group(1));
                if (line.startsWith("（") || line.startsWith("(")) {
                    if (top == null) result.roots.add(entry); else top.children.add(entry);
                    group = entry;
                } else {
                    result.roots.add(entry); top = entry; group = entry;
                }
                current = null; numberedParent = null; subdivision = null; continue;
            }
            if (line.matches("[小中大]随烦恼")) {
                Entry entry = category(line);
                if (group == null) result.roots.add(entry); else group.children.add(entry);
                // Keep the numbered items inside this subdivision.
                subdivision = entry; current = null; numberedParent = null; continue;
            }
            Matcher number = NUMBER.matcher(line);
            if (number.matches()) {
                Entry entry = new Entry(number.group(2).trim());
                if (number.group(1).contains(".") && numberedParent != null) {
                    numberedParent.children.add(entry);
                } else {
                    Entry target = group;
                    if (subdivision != null) target = subdivision;
                    if (target == null) result.roots.add(entry); else target.children.add(entry);
                    numberedParent = entry;
                }
                current = entry; continue;
            }
            if (current == null && group != null) {
                for (String name : line.split("[、，,]")) {
                    if (!name.trim().isEmpty()) group.children.add(new Entry(name.trim()));
                }
            } else if (current != null) {
                current.definition += (current.definition.isEmpty() ? "" : "\n") + line;
            } else {
                result.warnings.add("未识别归属：" + line);
            }
        }
        for (Entry entry : result.roots) validate(entry, result.warnings);
        return result;
    }

    private static Entry category(String text) {
        Matcher count = COUNT.matcher(text);
        int expected = count.find() ? chineseNumber(count.group(1)) : -1;
        Entry entry = new Entry(COUNT.matcher(text).replaceAll("").trim());
        entry.expected = expected;
        return entry;
    }

    private static int chineseNumber(String value) {
        if (value.matches("\\d+")) return Integer.parseInt(value);
        int sum = 0, digit = 0;
        String digits = "零一二三四五六七八九";
        for (char c : value.toCharArray()) {
            if (c == '十' || c == '百') { sum += (digit == 0 ? 1 : digit) * (c == '十' ? 10 : 100); digit = 0; }
            else { int index = digits.indexOf(c); if (index < 0) return -1; digit = index; }
        }
        return sum + digit;
    }

    private static int validate(Entry entry, List<String> warnings) {
        int count = 0;
        for (Entry child : entry.children) {
            int nested = validate(child, warnings);
            count += child.expected >= 0 || child.name.matches("[小中大]随烦恼") ? nested : 1;
        }
        if (entry.expected >= 0 && count != entry.expected)
            warnings.add(entry.name + "标注" + entry.expected + "种，识别到" + count + "项；请检查分隔或漏项。");
        return count;
    }

    private static void render(Entry entry, int depth, StringBuilder out) {
        for (int i = 0; i < depth; i++) out.append("  ");
        out.append(entry.name).append('\n');
        if (!entry.definition.isEmpty()) out.append(entry.definition).append('\n');
        for (Entry child : entry.children) render(child, depth + 1, out);
    }
}

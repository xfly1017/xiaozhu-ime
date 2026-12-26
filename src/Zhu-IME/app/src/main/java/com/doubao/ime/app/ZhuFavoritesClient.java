package com.doubao.ime.app;

import android.content.Context;
import android.content.ContentValues;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import java.util.ArrayList;
import java.util.List;

/** Access to this app's local keyboard favorites. */
public final class ZhuFavoritesClient {
    private static final String AUTHORITY = "co.heyin.focusime.imefavorites";
    private static final Uri BASE = Uri.parse("content://" + AUTHORITY);
    public interface Backend {
        List<Category> categories(Context context);
        List<Item> items(Context context);
        void addText(Context context, String text);
        void grantWechat(Context context, Uri fileUri);
    }

    public static final class Category {
        public final String id;
        public final String name;
        public Category(String id, String name) { this.id = id; this.name = name; }
    }

    public static final class Item {
        public final String id;
        public final String title;
        public final String text;
        public final String categoryId;
        public final String kind;
        public final String mime;
        public final Uri uri;
        public Item(String id, String title, String text, String categoryId,
                    String kind, String mime, Uri uri) {
            this.id = id;
            this.title = title;
            this.text = text;
            this.categoryId = categoryId;
            this.kind = kind;
            this.mime = mime;
            this.uri = uri;
        }
    }

    private static volatile Backend backend;

    public static void setBackend(Backend value) {
        if (value == null) throw new IllegalArgumentException("Favorites backend is required");
        backend = value;
    }

    public static List<Category> categories(Context context) {
        Backend value = backend;
        if (value != null) return value.categories(context);
        List<Category> result = new ArrayList<>();
        try (Cursor cursor = context.getContentResolver().query(
                BASE.buildUpon().appendPath("categories").build(), null, null, null, null)) {
            if (cursor == null) throw new IllegalStateException("Favorites provider unavailable");
            int id = cursor.getColumnIndexOrThrow("id");
            int name = cursor.getColumnIndexOrThrow("name");
            while (cursor.moveToNext()) result.add(new Category(cursor.getString(id), cursor.getString(name)));
        }
        return result;
    }

    public static List<Item> items(Context context) {
        Backend value = backend;
        if (value != null) return value.items(context);
        List<Item> result = new ArrayList<>();
        try (Cursor cursor = context.getContentResolver().query(
                BASE.buildUpon().appendPath("items").build(), null, null, null, null)) {
            if (cursor == null) throw new IllegalStateException("Favorites provider unavailable");
            int id = cursor.getColumnIndexOrThrow("id");
            int title = cursor.getColumnIndexOrThrow("title");
            int text = cursor.getColumnIndexOrThrow("text");
            int category = cursor.getColumnIndexOrThrow("categoryId");
            int kind = cursor.getColumnIndexOrThrow("kind");
            int mime = cursor.getColumnIndexOrThrow("mime");
            int uri = cursor.getColumnIndexOrThrow("uri");
            while (cursor.moveToNext()) {
                String address = cursor.getString(uri);
                result.add(new Item(cursor.getString(id), cursor.getString(title), cursor.getString(text),
                        cursor.getString(category), cursor.getString(kind), cursor.getString(mime),
                        address == null || address.isEmpty() ? null : Uri.parse(address)));
            }
        }
        return result;
    }

    public static void addText(Context context, String text) {
        Backend value = backend;
        if (value != null) { value.addText(context, text); return; }
        ContentValues values = new ContentValues();
        values.put("text", text);
        Uri result = context.getContentResolver().insert(BASE.buildUpon().appendPath("text").build(), values);
        if (result == null) throw new IllegalStateException("Could not add favorite");
    }

    public static void grantWechat(Context context, Uri fileUri) {
        Backend value = backend;
        if (value != null) { value.grantWechat(context, fileUri); return; }
        if (fileUri == null || !AUTHORITY.equals(fileUri.getAuthority()) ||
                fileUri.getPathSegments().size() != 2 ||
                !"file".equals(fileUri.getPathSegments().get(0))) {
            throw new IllegalArgumentException("Invalid favorite file URI");
        }
        Bundle args = new Bundle();
        args.putString("package", "com.tencent.mm");
        Bundle result = context.getContentResolver().call(BASE, "grant", fileUri.getLastPathSegment(), args);
        if (result == null || !fileUri.toString().equals(result.getString("uri"))) {
            throw new IllegalStateException("Could not grant file access to WeChat");
        }
    }

    private ZhuFavoritesClient() {}
}

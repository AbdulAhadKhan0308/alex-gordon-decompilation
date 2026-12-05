package org.alexgordon.terrain;

import android.content.ContentResolver;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/** Only reads the user-selected tree; document IDs are opaque and not filesystem paths. */
final class GameFolder {
    private final ContentResolver resolver;
    private final Uri tree;
    private final Map<String, Map<String, String>> directories = new HashMap<>();

    GameFolder(ContentResolver resolver, Uri tree) {
        this.resolver = resolver;
        this.tree = tree;
    }

    private Map<String, String> children(String parent) throws IOException {
        Map<String, String> entries = directories.get(parent);
        if (entries != null) return entries;
        entries = new HashMap<>();
        Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parent);
        String[] fields = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME};
        try (Cursor c = resolver.query(uri, fields, null, null, null)) {
            if (c == null || c.getExtras().getBoolean(DocumentsContract.EXTRA_LOADING))
                throw new IOException("Folder listing unavailable. Select a local copy of data.");
            while (c.moveToNext()) {
                String name = c.getString(1);
                if (name == null || c.isNull(0)) throw new IOException("Invalid folder entry");
                if (entries.put(name.toLowerCase(Locale.ROOT), c.getString(0)) != null)
                    throw new IOException("Ambiguous filename: " + name);
            }
        }
        directories.put(parent, entries);
        return entries;
    }

    private byte[] read(String path, boolean optional) throws IOException {
        String id = DocumentsContract.getTreeDocumentId(tree);
        String[] parts = path.split("/");
        for (int i = 0; i < parts.length; i++) {
            id = children(id).get(parts[i]);
            if (id == null) {
                if (optional && i == parts.length - 1) return null;
                throw new IOException("Missing " + path + ". Choose the game's data folder.");
            }
        }
        Uri uri = DocumentsContract.buildDocumentUriUsingTree(tree, id);
        try (InputStream in = resolver.openInputStream(uri)) {
            if (in == null) throw new IOException("Cannot open " + path);
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[16384];
            int n;
            while ((n = in.read(buf)) != -1) {
                if (out.size() + n > 16 * 1024 * 1024) throw new IOException("Asset too large: " + path);
                out.write(buf, 0, n);
            }
            return out.toByteArray();
        }
    }

    NativeLevel load() throws IOException { return load(false); }

    NativeLevel load(boolean play) throws IOException {
        byte[] map = read("maps/map1-1.map", false);
        byte[] wrf = read("maps/map1-1.wrf", !play);
        byte[] ini = wrf == null ? null : read("objects/hero/cat.ini", false);
        NativeLevel level = new NativeLevel(map, wrf, ini, play ? read("objects/bonus/bonus.ini",false) : null,
                play ? read("objects/checkpoint/checkpoint.ini",false) : null);
        boolean complete = false;
        try {
            for (String key : level.spriteKeys()) {
                String jpg = key + ".jpg";
                byte[] color = read(jpg, false);
                int split = key.lastIndexOf('/') + 1;
                byte[] mask = read(key.substring(0, split) + "_" + key.substring(split) + ".tga",
                        !key.startsWith("objects/hero/") && !key.startsWith("objects/bonus/") &&
                        !key.startsWith("objects/checkpoint/"));
                BitmapFactory.Options options = new BitmapFactory.Options();
                options.inJustDecodeBounds = true;
                BitmapFactory.decodeByteArray(color, 0, color.length, options);
                if (options.outWidth <= 0 || options.outHeight <= 0 ||
                        (long) options.outWidth * options.outHeight > 4 * 1024 * 1024)
                    throw new IOException("Invalid image dimensions: " + jpg);
                options.inJustDecodeBounds = false;
                options.inScaled = false;
                options.inPreferredConfig = Bitmap.Config.ARGB_8888;
                Bitmap bitmap = BitmapFactory.decodeByteArray(color, 0, color.length, options);
                if (bitmap == null) throw new IOException("Cannot decode " + jpg);
                try {
                    int w = bitmap.getWidth(), h = bitmap.getHeight();
                    int[] pixels = new int[w * h];
                    bitmap.getPixels(pixels, 0, w, 0, 0, w, h);
                    level.texture(key, w, h, pixels, mask);
                } finally { bitmap.recycle(); }
            }
            complete = true;
            return level;
        } finally {
            if (!complete) level.close();
        }
    }
}

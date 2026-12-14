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
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Comparator;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Pattern;

/** Only reads the user-selected tree; document IDs are opaque and not filesystem paths. */
final class GameFolder {
    static final String FIRST="1-1";
    private static final Pattern STAGE=Pattern.compile("[1-9][0-9]?-[1-9][0-9]?");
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

    NativeLevel load() throws IOException { return load(FIRST,false,null); }

    List<String> stages() throws IOException {
        String maps=children(DocumentsContract.getTreeDocumentId(tree)).get("maps");
        if (maps==null) throw new IOException("Missing maps directory");
        Map<String,String> files=children(maps);
        List<String> levels=new ArrayList<>();
        for (String name:files.keySet()) {
            if (!name.startsWith("map") || !name.endsWith(".map") || name.length()<=7) continue;
            String id=name.substring(3,name.length()-4);
            if (STAGE.matcher(id).matches() && files.containsKey("map"+id+".wrf")) levels.add(id);
        }
        levels.sort(Comparator.comparingInt(id -> {
            int dash=id.indexOf('-');
            return 100*Integer.parseInt(id.substring(0,dash))+Integer.parseInt(id.substring(dash+1));
        }));
        return levels;
    }

    String next(String id, List<String> available) throws IOException {
        byte[] world=read("maps/map.map",true);
        String next;
        if (world==null) {
            int dash=id.indexOf('-');
            next=id.substring(0,dash+1)+(Integer.parseInt(id.substring(dash+1))+1);
        } else {
            List<String> campaign=Arrays.asList(NativeLevel.campaign(world));
            int i=campaign.indexOf(id);
            if (i<0 || i+1>=campaign.size()) return null;
            next=campaign.get(i+1);
        }
        return available.contains(next) ? next : null;
    }

    private static String maskPath(String path) {
        int split=path.lastIndexOf('/')+1;
        return path.substring(0,split)+"_"+path.substring(split);
    }

    private Bitmap decode(String path) throws IOException { return decode(read(path,false),path); }

    private static Bitmap decode(byte[] data, String path) throws IOException {
        BitmapFactory.Options opts=new BitmapFactory.Options();
        opts.inJustDecodeBounds=true;
        BitmapFactory.decodeByteArray(data,0,data.length,opts);
        if (opts.outWidth<=0 || opts.outHeight<=0 || (long)opts.outWidth*opts.outHeight>4*1024*1024)
            throw new IOException("Invalid image dimensions: "+path);
        opts.inJustDecodeBounds=false;
        opts.inScaled=false;
        opts.inPreferredConfig=Bitmap.Config.ARGB_8888;
        Bitmap bitmap=BitmapFactory.decodeByteArray(data,0,data.length,opts);
        if (bitmap==null) throw new IOException("Cannot decode "+path);
        return bitmap;
    }

    // Interface sprites have a grayscale companion `_name` (GIF or JPEG, not always the colour's format).
    private Bitmap hudSprite(String path) throws IOException {
        return hudSprite(path,maskPath(path.substring(0,path.lastIndexOf('.'))));
    }

    private Bitmap hudSprite(String path,String stem) throws IOException {
        Bitmap color=decode(path);
        try {
            String found=null;
            byte[] bytes=null;
            for (String ext : new String[]{path.substring(path.lastIndexOf('.')),".gif",".jpg"}) {
                bytes=read(stem+ext,true);
                if (bytes!=null) { found=stem+ext; break; }
            }
            if (bytes==null) throw new IOException("Missing mask for "+path);
            Bitmap mask=decode(bytes,found);
            try {
                int w=color.getWidth(), h=color.getHeight();
                if (w!=mask.getWidth() || h!=mask.getHeight()) throw new IOException("HUD mask size differs: "+path);
                int[] pixels=new int[w*h], row=new int[w];
                color.getPixels(pixels,0,w,0,0,w,h);
                for (int y=0;y<h;y++) {
                    mask.getPixels(row,0,w,0,y,w,1);
                    for (int x=0;x<w;x++) pixels[y*w+x]=(pixels[y*w+x]&0x00ffffff)|((row[x]&255)<<24);
                }
                Bitmap result=Bitmap.createBitmap(pixels,w,h,Bitmap.Config.ARGB_8888);
                result.setDensity(Bitmap.DENSITY_NONE);
                return result;
            } finally { mask.recycle(); }
        } finally { color.recycle(); }
    }

    // Effect sprites (rock chips, dust, rays) are GIFs; an optional grayscale `_name.gif` holds the alpha.
    private void gifTexture(NativeLevel level, String key, byte[] gif) throws IOException {
        Bitmap color=decode(gif,key+".gif");
        try {
            int w=color.getWidth(), h=color.getHeight();
            int[] pixels=new int[w*h];
            color.getPixels(pixels,0,w,0,0,w,h);
            byte[] maskBytes=read(maskPath(key+".gif"),true);
            if (maskBytes!=null) {
                Bitmap mask=decode(maskBytes,maskPath(key+".gif"));
                try {
                    if (mask.getWidth()!=w || mask.getHeight()!=h) throw new IOException("GIF mask size differs: "+key);
                    int[] row=new int[w];
                    for (int y=0;y<h;y++) {
                        mask.getPixels(row,0,w,0,y,w,1);
                        for (int x=0;x<w;x++) pixels[y*w+x]=(pixels[y*w+x]&0x00ffffff)|(((row[x]>>>16)&255)<<24);
                    }
                } finally { mask.recycle(); }
            }
            level.texture(key,w,h,pixels,null);
        } finally { color.recycle(); }
    }

    PlayHud loadHud(String stage) throws IOException {
        PlayHud.Art art=new PlayHud.Art();
        art.money=hudSprite("images/gamemenu/score.gif");
        art.stars=hudSprite("images/gamemenu/stars.jpg");
        art.menu=hudSprite("shop/menu_botton.jpg");
        art.livesStrip=hudSprite("images/gamemenu/downitams_left.jpg");
        art.levelPlate=hudSprite("images/gamemenu/downitams_right.jpg");
        art.heart=hudSprite("images/gamemenu/heart.gif");
        art.oxygenBack=hudSprite("images/gamemenu/oxigen_empty.jpg");
        // The shipped fill mask spells oxygen differently from the colour plane.
        art.oxygenFill=hudSprite("images/gamemenu/oxigen_full.jpg","images/gamemenu/_oxygen_full");
        art.font=new BitmapFont(read("images/font/posterbodonibt.txt",false),hudSprite("images/font/posterbodonibt.gif"));
        art.banner=new BitmapFont(read("images/font/stage.txt",false),hudSprite("images/font/stage.gif"));
        return new PlayHud(art,stage);
    }

    NativeLevel load(String stage,boolean play,NativeLevel.Progress previous) throws IOException {
        if (!STAGE.matcher(stage).matches()) throw new IOException("Invalid stage: "+stage);
        String stem="maps/map"+stage;
        byte[] map = read(stem+".map", false);
        byte[] wrf = read(stem+".wrf", !play);
        byte[] ini = wrf == null ? null : read("objects/hero/cat.ini", false);
        NativeLevel level = new NativeLevel(map, wrf, ini, play ? read("objects/bonus/bonus.ini",false) : null,
                play ? read("objects/checkpoint/checkpoint.ini",false) : null,
                play ? read("objects/turtle/turtle.ini",false) : null,
                play ? read("objects/entrance/entrance.ini",false) : null,previous);
        boolean complete = false;
        try {
            for (String key : level.spriteKeys()) {
                byte[] mask = read(maskPath(key + ".tga"),
                        !key.startsWith("objects/hero/") && !key.startsWith("objects/bonus/") &&
                        !key.startsWith("objects/checkpoint/") && !key.startsWith("objects/turtle/"));
                byte[] jpeg = read(key + ".jpg", true);
                if (jpeg == null) {
                    byte[] gif = read(key + ".gif", true);
                    if (gif != null) { gifTexture(level, key, gif); continue; }
                    // A few sprites exist only as TGA (door pupils, gate sheen, water caustics).
                    level.textureTga(key, read(key + ".tga", false), mask);
                    continue;
                }
                Bitmap bitmap=decode(jpeg, key + ".jpg");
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

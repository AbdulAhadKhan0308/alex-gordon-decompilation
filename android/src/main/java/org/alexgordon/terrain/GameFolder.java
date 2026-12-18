package org.alexgordon.terrain;

import android.content.ContentResolver;
import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.content.res.AssetManager;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.util.Log;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.function.IntConsumer;
import java.util.regex.Pattern;

/** Reads one source at a time: packaged assets or a read-only Android document tree. */
final class GameFolder {
    static final String FIRST="1-1";
    static final Uri BUNDLED=Uri.parse("asset:///data");
    private static final Pattern STAGE=Pattern.compile("[1-9][0-9]?-[1-9][0-9]?");
    private final ContentResolver resolver;
    private final Uri tree;
    private final AssetManager assets;
    private final String root;
    private final Map<String, Map<String, String>> directories = new HashMap<>();
    private Route route;
    private ScreenArt.Book book;
    private ScreenArt home;

    static final class Stop {
        final String id,hint,previousMain;
        final int area,stage,x,y,cost;
        final boolean bonus;
        Stop(int area,int stage,int x,int y,boolean bonus,int cost,String hint,String previousMain) {
            id=area+"-"+stage;
            this.area=area; this.stage=stage; this.x=x; this.y=y;
            this.bonus=bonus; this.cost=cost; this.hint=hint; this.previousMain=previousMain;
        }
    }

    static final class Route {
        final List<String> main=new ArrayList<>();
        final Map<String,Stop> stops=new LinkedHashMap<>();
        int[] dots=new int[0];

        // Called in numeric stage order by NativeLevel.route.
        private void add(int area,int stage,int x,int y,boolean bonus,int cost,String hint) {
            Stop stop=new Stop(area,stage,x,y,bonus,cost,hint,main.isEmpty() ? null : main.get(main.size()-1));
            stops.put(stop.id,stop);
            if (!bonus) main.add(stop.id);
        }

        String nextOnMap(String stage,List<String> installed) {
            boolean found=false;
            for (Stop stop:stops.values()) {
                if (found && installed.contains(stop.id)) return stop.id;
                if (stop.id.equals(stage)) found=true;
            }
            return null;
        }
    }

    GameFolder(Context context, Uri tree) {
        resolver = context.getContentResolver();
        this.tree = tree;
        assets=BUNDLED.equals(tree) ? context.getAssets() : null;
        root=assets!=null ? "data" : DocumentsContract.getTreeDocumentId(tree);
    }

    static boolean hasBundle(AssetManager assets) throws IOException {
        String[] names=assets.list("data");
        return names!=null && names.length>0;
    }

    private static void addEntry(Map<String,String> entries,String name,String id) throws IOException {
        if (name==null || id==null) throw new IOException("Invalid folder entry");
        if (entries.put(name.toLowerCase(Locale.ROOT),id)!=null)
            throw new IOException("Ambiguous filename: "+name);
    }

    private Map<String, String> children(String parent) throws IOException {
        Map<String, String> entries = directories.get(parent);
        if (entries != null) return entries;
        entries = new HashMap<>();
        if (assets!=null) {
            String[] names=assets.list(parent);
            if (names==null) throw new IOException("Cannot list built-in folder: "+parent);
            // Some asset readers enumerate relative paths rather than just immediate children.
            HashSet<String> children=new HashSet<>();
            for (String path:names) {
                int slash=path.indexOf('/');
                String name=slash<0 ? path : path.substring(0,slash);
                if (children.add(name)) addEntry(entries,name,parent+"/"+name);
            }
        } else {
            Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parent);
            String[] fields = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME};
            try (Cursor c = resolver.query(uri, fields, null, null, null)) {
                if (c == null || c.getExtras().getBoolean(DocumentsContract.EXTRA_LOADING))
                    throw new IOException("Folder listing unavailable. Select a local copy of data.");
                while (c.moveToNext()) addEntry(entries,c.getString(1),c.getString(0));
            }
        }
        directories.put(parent, entries);
        return entries;
    }

    private String entry(String path, boolean optional) throws IOException {
        String id = root;
        String[] parts = path.split("/");
        for (int i = 0; i < parts.length; i++) {
            id = children(id).get(parts[i]);
            if (id == null) {
                if (optional && i == parts.length - 1) return null;
                throw new IOException("Missing " + path + ". Choose the game's data folder.");
            }
        }
        return id;
    }

    boolean has(String path) throws IOException {
        String id=root;
        for (String part:path.split("/")) {
            id=children(id).get(part);
            if (id==null) return false;
        }
        return true;
    }

    ScreenArt.Book book() throws IOException {
        if (book==null) book=new ScreenArt.Book(read("resources.xml",false));
        return book;
    }

    ScreenArt home(IntConsumer progress) throws IOException {
        if (home==null) home=ScreenArt.home(this,progress);
        return home;
    }

    AssetFileDescriptor audio(String directory,String name) throws IOException {
        if (!children(root).containsKey(directory)) return null;
        String path=directory+"/"+name+".ogg";
        String id=entry(path,true);
        if (id==null) {
            Log.w("GameFolder","Missing optional audio: "+path);
            return null;
        }
        AssetFileDescriptor file=assets!=null ? assets.openFd(id) :
                resolver.openAssetFileDescriptor(DocumentsContract.buildDocumentUriUsingTree(tree,id),"r");
        if (file==null) throw new IOException("Cannot open "+path);
        return file;
    }

    // Also called synchronously by NativeLevel.open for the descriptors used by this map.
    byte[] read(String path, boolean optional) throws IOException {
        String id=entry(path,optional);
        if (id==null) return null;
        try (InputStream in=assets!=null ? assets.open(id) :
                resolver.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree,id))) {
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
        String maps=children(root).get("maps");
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

    Route route() throws IOException {
        if (route==null) {
            byte[] world=read("maps/map.map",true);
            Route result=new Route();
            if (world!=null) result.dots=NativeLevel.route(world,result);
            route=result;
        }
        return route;
    }

    String musicTrack(String id,boolean timed) throws IOException {
        List<String> main=route().main;
        boolean bonus=main.isEmpty() ? timed : !main.contains(id);
        return bonus ? "bonus" : "theme"+id.substring(0,id.indexOf('-'));
    }

    String next(String id, List<String> available) throws IOException {
        List<String> main=route().main;
        String next;
        if (main.isEmpty()) {
            int dash=id.indexOf('-');
            next=id.substring(0,dash+1)+(Integer.parseInt(id.substring(dash+1))+1);
        } else {
            int i=main.indexOf(id);
            if (i<0 || i+1>=main.size()) return null;
            next=main.get(i+1);
        }
        return available.contains(next) ? next : null;
    }

    private static String maskPath(String path) {
        int split=path.lastIndexOf('/')+1;
        return path.substring(0,split)+"_"+path.substring(split);
    }

    private Bitmap decode(String path) throws IOException { return decode(read(path,false),path); }

    private static Bitmap decode(byte[] data, String path) throws IOException {
        if (path.endsWith(".tga")) {
            if (data.length<18) throw new IOException("Truncated TGA: "+path);
            int width=(data[12]&255)+((data[13]&255)<<8),height=(data[14]&255)+((data[15]&255)<<8);
            if (width==0 || height==0 || (long)width*height>4*1024*1024)
                throw new IOException("Invalid TGA dimensions: "+path);
            Bitmap image=Bitmap.createBitmap(NativeLevel.tgaPixels(data),width,height,Bitmap.Config.ARGB_8888);
            image.setDensity(Bitmap.DENSITY_NONE);
            return image;
        }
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

    BitmapFont font(String id) throws IOException {
        String stem="images/font/"+id;
        return new BitmapFont(read(stem+".txt",false),hudSprite(stem+".gif"));
    }

    // Some menu and story descriptions use a logical extension, not the on-disk one.
    Bitmap picture(String stem) throws IOException {
        if (!stem.matches("[a-z0-9_-]+(/[a-z0-9_-]+)+")) throw new IOException("Invalid image key: "+stem);
        for (String ext:new String[]{".jpg",".gif",".tga"}) {
            if (has(stem+ext)) return sprite(stem+ext,maskPath(stem),false);
        }
        throw new IOException("Missing image: "+stem);
    }

    private Bitmap hudSprite(String path) throws IOException {
        return sprite(path,maskPath(path.substring(0,path.lastIndexOf('.'))),true);
    }

    private Bitmap sprite(String path,String stem,boolean requiredMask) throws IOException {
        Bitmap color=decode(path);
        boolean keepColor=false;
        try {
            String found=null;
            byte[] bytes=null;
            for (String ext : new String[]{".gif",".jpg",".tga"}) {
                bytes=read(stem+ext,true);
                if (bytes!=null) { found=stem+ext; break; }
            }
            if (bytes==null) {
                if (requiredMask) throw new IOException("Missing mask for "+path);
                keepColor=true;
                color.setDensity(Bitmap.DENSITY_NONE);
                return color;
            }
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
        } finally { if (!keepColor) color.recycle(); }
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

    private String[] guideText(String[] ids,PlayHud.Art art,boolean secrets) throws IOException {
        String[] messages=new String[ids.length];
        if (ids.length==0 && !secrets) return messages;
        if (secrets) {
            art.secretTitle=book().text("secret1");
            art.secretText=book().text("secret2");
        }
        for (int i=0;i<ids.length;i++) messages[i]=book().text(ids[i]);
        return messages;
    }

    static void mobileHints(Map<String,String> hints) {
        hints.put("tu_jump","Press Jump to leap.");
        hints.put("tu_water","Swim with Left, Right, Up and Down. Move up to breathe.");
        hints.put("tu_water_jump","Swim up to the surface, then press Jump to leave the water.");
        hints.put("tu_water_hit","Hold Boost while swimming to defeat fish. It uses more air.");
        hints.put("tu_vertical_rope","Grab a rope in the air. Climb with Up and Down. Swing with Left and Right.");
        hints.put("tu_vertical_rope1","Press Jump to leap from a hanging rope.");
        hints.put("tu_vertical_rope2","Move left and right to swing on a hanging rope.");
        hints.put("tu_horizont_rope","Use Left and Right to move across a rope.");
        hints.put("tu_horizont_rope1","Press Down to drop from the rope, or Jump to leap from it.");
        hints.put("tu_doublejump","Press Jump a second time in the air for extra height.");
        hints.put("tu_rotate","Jump into a rotating barrel. Press Jump again when it points the way you want to go.");
        hints.put("tu_dog","Hold Boost on the ground to tiptoe past a sleeping guard.");
    }

    PlayHud loadHud(String stage,NativeLevel level) throws IOException {
        PlayHud.Art art=new PlayHud.Art();
        art.money=hudSprite("images/gamemenu/score.gif");
        art.stars=hudSprite("images/gamemenu/stars.jpg");
        art.menu=hudSprite("shop/menu_botton.jpg");
        art.livesStrip=hudSprite("images/gamemenu/downitams_left.jpg");
        art.levelPlate=hudSprite("images/gamemenu/downitams_right.jpg");
        art.heart=hudSprite("images/gamemenu/heart.gif");
        art.oxygenBack=hudSprite("images/gamemenu/oxigen_empty.jpg");
        // The shipped fill mask spells oxygen differently from the colour plane.
        art.oxygenFill=sprite("images/gamemenu/oxigen_full.jpg","images/gamemenu/_oxygen_full",true);
        NativeLevel.Progress progress=level.progress();
        List<String> main=route().main;
        if (!main.isEmpty() && stage.equals(main.get(main.size()-1))) art.cleared=book().text("game_win");
        art.hints=guideText(level.hints(),art,progress.totalSecrets>0);
        if (art.hints.length!=0) art.hintPlate=hudSprite("images/gamemenu/tutwindow.gif");
        if (progress.limit>0) {
            art.time=hudSprite("images/gamemenu/time.jpg");
            art.timeout=book().text("game_timeout");
        }
        if (progress.required>0) {
            art.treasure=hudSprite("images/gamemenu/treasures.jpg");
            art.cleared=book().text("game_item_gather0");
            art.clearedSecond=book().text("game_item_gather1");
        }
        int[] icons=level.bonusIcons();
        if (icons.length!=0) {
            art.bonusIcons=Bitmap.createBitmap(icons,32,icons.length/32,Bitmap.Config.ARGB_8888);
            art.bonusBoard=hudSprite("images/gamemenu/bonus_board.jpg");
            art.bonusFont=font("stage_name");
        }
        art.font=font("posterbodonibt");
        art.banner=font("stage");
        return new PlayHud(art,stage);
    }

    NativeLevel load(String stage,boolean play,NativeLevel.Progress previous) throws IOException {
        return load(stage,play,previous,null);
    }

    NativeLevel load(String stage,boolean play,NativeLevel.Progress previous,IntConsumer progress) throws IOException {
        if (!STAGE.matcher(stage).matches()) throw new IOException("Invalid stage: "+stage);
        String stem="maps/map"+stage;
        byte[] map = read(stem+".map", false);
        byte[] wrf = read(stem+".wrf", !play);
        Stop stop=play ? route().stops.get(stage) : null;
        NativeLevel level = new NativeLevel(map,wrf,this,play,previous,stop!=null && stop.bonus);
        boolean complete = false;
        try {
            String[] keys=level.spriteKeys();
            int percent=0;
            for (int i=0;i<keys.length;i++) {
                if (progress!=null && 90*i/keys.length>=percent+2) {
                    percent=90*i/keys.length;
                    progress.accept(percent);
                }
                String key=keys[i];
                byte[] mask = read(maskPath(key + ".tga"),
                        !key.startsWith("objects/hero/") && !key.startsWith("objects/bonus/") &&
                        !key.startsWith("objects/checkpoint/") && !key.startsWith("objects/turtle/"));
                byte[] jpeg = read(key + ".jpg", true);
                if (jpeg == null) {
                    byte[] gif = read(key + ".gif", true);
                    if (gif != null) { gifTexture(level, key, gif); continue; }
                    // A few sprites exist only as TGA (door pupils, gate sheen, water caustics).
                    byte[] tga=read(key+".tga",play && key.contains("/decor/"));
                    if (tga==null) {
                        level.omitDecoration(key);
                        Log.w("GameFolder","Missing foreground decoration in "+stage+": "+key);
                    } else level.textureTga(key,tga,mask);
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

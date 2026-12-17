package org.alexgordon.terrain;

import android.content.SharedPreferences;
import android.net.Uri;
import android.util.Base64;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.zip.CRC32;

/** One app-private checkpoint per folder and stage, plus the most recently played stage. */
final class PlaySave {
    private final SharedPreferences prefs;
    private final String key;

    PlaySave(SharedPreferences prefs,Uri folder) {
        this(prefs,folder,0);
    }

    PlaySave(SharedPreferences prefs,Uri folder,int player) {
        this.prefs=prefs;
        key="play:"+folder+(player==0 ? "" : ":player:"+player);
    }

    String stage() { return prefs.getString(key,null); }
    String name() { return prefs.getString(key+":name","Player"); }
    void name(String name) { prefs.edit().putString(key+":name",name).apply(); }
    int score() { return prefs.getInt(key+":earned",0); }
    int balance() { return score()-prefs.getInt(key+":spent",0); }
    int upgrade(String part) { return prefs.getInt(key+":upgrade:"+part,0); }
    int stars(String stage) { return prefs.getInt(slot(stage)+":bestStars",prefs.getInt(slot(stage)+":stars",-1)); }
    boolean firstVisit() { return !prefs.getBoolean(key+":islandVisited",false); }
    void visited() { prefs.edit().putBoolean(key+":islandVisited",true).apply(); }

    // The first purchase in each category costs 3000 in the recording. Keep the same price for later tiers.
    static final int PRICE=3000;

    void buy(String part,int expected) throws IOException {
        if (!java.util.Arrays.asList(ScreenArt.PARTS).contains(part) || expected<0 || expected>=5 || upgrade(part)!=expected)
            throw new IOException("That upgrade is no longer available");
        if (balance()<PRICE) throw new IOException("Collect more money to buy this upgrade");
        if (!prefs.edit().putInt(key+":upgrade:"+part,expected+1)
                .putInt(key+":spent",prefs.getInt(key+":spent",0)+PRICE).commit())
            throw new IOException("Could not save island purchase");
    }

    private String slot(String stage) { return key+":state:"+stage; }

    boolean has(String stage) {
        return prefs.contains(slot(stage)) || (stage.equals(stage()) && prefs.contains(key+":state"));
    }

    String label(String stage) {
        if (!has(stage)) return stage;
        int stars=prefs.getInt(slot(stage)+":stars",-1);
        if (stars<0) return stage+"   Saved";
        return stage+"   Cleared"+(stars>0 ? "   Stars: "+stars : "");
    }

    void write(String stage,NativeLevel level) throws IOException {
        int[] values=level.snapshot();
        ByteBuffer data=ByteBuffer.allocate(12+values.length*4);
        data.putLong(level.mapSignature);
        for (int value:values) data.putInt(value);
        CRC32 check=new CRC32();
        check.update(data.array(),0,data.position());
        data.putInt((int)check.getValue());
        String encoded=Base64.encodeToString(data.array(),Base64.NO_WRAP);
        SharedPreferences.Editor change=prefs.edit();
        String legacy=prefs.getString(key+":state",null);
        String previous=stage();
        if (legacy!=null && previous!=null) {
            if (!stage.equals(previous)) change.putString(slot(previous),legacy);
            change.remove(key+":state");
        }
        NativeLevel.Progress current=level.progress();
        if (current.outcome==NativeLevel.COMPLETE) {
            String best=slot(stage)+":best";
            int previousBest=prefs.getInt(best,0);
            // Campaign scores already contain earlier courses. Only bank an improvement on this stage.
            if (current.stageEarnings>previousBest) {
                int improvement=current.stageEarnings-previousBest;
                if (score()>Integer.MAX_VALUE-improvement) throw new IOException("Invalid total score");
                change.putInt(best,current.stageEarnings).putInt(key+":earned",score()+improvement);
            }
            change.putInt(slot(stage)+":bestStars",Math.max(stars(stage),current.starCount()));
        }
        change.putString(key,stage).putString(slot(stage),encoded)
                .putInt(slot(stage)+":stars",current.outcome==NativeLevel.COMPLETE ? current.starCount() : -1);
        if (!change.commit())
            throw new IOException("Could not save level "+stage);
    }

    void restore(String stage,NativeLevel level) throws IOException {
        String encoded=prefs.getString(slot(stage),null);
        if (encoded==null && stage.equals(stage())) encoded=prefs.getString(key+":state",null);
        if (encoded==null) throw new IOException("No save for level "+stage);
        byte[] bytes;
        try { bytes=Base64.decode(encoded,Base64.NO_WRAP); }
        catch (IllegalArgumentException e) { throw new IOException("Damaged save for "+stage,e); }
        if (bytes.length<16 || bytes.length%4!=0) throw new IOException("Invalid save length");
        CRC32 check=new CRC32();
        check.update(bytes,0,bytes.length-4);
        ByteBuffer data=ByteBuffer.wrap(bytes);
        if (data.getInt(bytes.length-4)!=(int)check.getValue()) throw new IOException("Damaged save for "+stage);
        if (data.getLong()!=level.mapSignature) throw new IOException("Map has changed. Start a new game.");
        int[] values=new int[bytes.length/4-3];
        data.asIntBuffer().get(values);
        level.restore(values);
    }
}

package org.alexgordon.terrain;

import android.content.SharedPreferences;
import android.net.Uri;
import android.util.Base64;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.zip.CRC32;

/** One app-private checkpoint per selected folder. All writes run on the level worker. */
final class PlaySave {
    private final SharedPreferences prefs;
    private final String key;

    PlaySave(SharedPreferences prefs,Uri folder) {
        this.prefs=prefs;
        key="play:"+folder;
    }

    String stage() { return prefs.getString(key,null); }

    void write(String stage,NativeLevel level) throws IOException {
        int[] values=level.snapshot();
        ByteBuffer data=ByteBuffer.allocate(12+values.length*4);
        data.putLong(level.mapSignature);
        for (int value:values) data.putInt(value);
        CRC32 check=new CRC32();
        check.update(data.array(),0,data.position());
        data.putInt((int)check.getValue());
        String encoded=Base64.encodeToString(data.array(),Base64.NO_WRAP);
        if (!prefs.edit().putString(key,stage).putString(key+":state",encoded).commit())
            throw new IOException("Could not save level "+stage);
    }

    void restore(String stage,NativeLevel level) throws IOException {
        String encoded=prefs.getString(key+":state",null);
        if (encoded==null || !stage.equals(stage())) throw new IOException("No save for level "+stage);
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

package org.alexgordon.terrain;

import java.io.IOException;
import java.util.zip.CRC32;

/** The activity serializes all calls (including close) on its render worker. */
final class NativeLevel implements AutoCloseable {
    static { System.loadLibrary("alexterrain"); }
    private long handle;
    final long mapSignature;
    final int mapWidth,mapHeight;
    final boolean bonus;

    NativeLevel(byte[] map, byte[] wrf, GameFolder folder, boolean play, Progress previous,boolean bonus) throws IOException {
        this.bonus=bonus;
        CRC32 crc=new CRC32();
        crc.update(map);
        if (wrf!=null) crc.update(wrf);
        mapSignature=crc.getValue();
        handle = open(map,wrf,folder,play,
                previous==null ? 0 : previous.score,previous==null ? 3 : previous.lives);
        if (play) {
            int[] size=world(handle);
            mapWidth=size[2];
            mapHeight=size[3];
        } else {
            mapWidth=mapHeight=0;
        }
    }
    String[] spriteKeys() throws IOException { return keys(handle); }
    void omitDecoration(String key) throws IOException { omitDecoration(handle,key); }
    String[] hints() throws IOException { return hints(handle); }
    int[] bonusIcons() throws IOException { return bonusIcons(handle); }
    void texture(String key, int w, int h, int[] rgb, byte[] mask) throws IOException {
        put(handle, key, w, h, rgb, mask);
    }
    /** For sprites the game ships only as TGA, decoded natively. */
    void textureTga(String key, byte[] tga, byte[] mask) throws IOException { putTga(handle, key, tga, mask); }
    int[] bounds() throws IOException { return world(handle); }
    float[] playerAnchor() throws IOException { return anchor(handle); }
    int advance(int ticks, int direction, boolean jump) throws IOException { return advance(ticks,direction,0,jump,false); }
    int advance(int ticks, int x, int y, boolean jump, boolean boost) throws IOException {
        return step(handle,ticks,x,y,jump,boost);
    }
    void respawn() throws IOException { respawnAtCheckpoint(handle); }
    /** Back to the level's opening state: start position, all coins, turtles and the closed door. */
    void restart() throws IOException { restartLevel(handle); }
    int[] snapshot() throws IOException { return saveState(handle); }
    void restore(int[] data) throws IOException { restoreState(handle,data); }
    static final int PLAYING=0, COMPLETE=1, GAME_OVER=2, FAILED=3;
    static final class Progress {
        static final int BONUS_STARS=30;
        final int coins, totalCoins, starMask, starSlots, score, checkpoint, lives, health, outcome, outcomeTicks;
        final int airPermille, grip, seconds;
        final int limit, required, treasure, secrets, totalSecrets, hint, sounds;
        final int defeated, totalEnemies, secretTicks, stageEarnings, treasureValue;
        final boolean bonus;
        private final int[] values;
        Progress(int[] values,boolean bonus) {
            this.values=values;
            coins=values[0]; totalCoins=values[1]; starMask=values[2]; starSlots=values[3];
            score=values[4]; checkpoint=values[5]; lives=values[6]; health=values[7];
            outcome=values[8]; outcomeTicks=values[9];
            airPermille=values[10]; grip=values[11]; seconds=values[12];
            limit=values[13]; required=values[14]; treasure=values[15];
            secrets=values[16]; totalSecrets=values[17]; hint=values[18]; sounds=values[23];
            defeated=values[24]; totalEnemies=values[25]; secretTicks=values[26];
            stageEarnings=values[27]; treasureValue=values[28];
            this.bonus=bonus || limit>0;
        }
        int starCount() { return Integer.bitCount(starMask); }
        boolean timedOut() { return outcome==FAILED && limit>0 && seconds>=limit; }
        boolean scored() { return outcome==COMPLETE || timedOut(); }
        int resultStars() {
            if (!bonus) return starCount();
            if (!scored()) return 0;
            if (outcome==COMPLETE && required>0) return BONUS_STARS;
            // The recorded timeouts award 13 for 1000/1500 and 10 for 550/1050, not stars per item.
            int collected=treasureValue==0 ? 0 : Math.round(20f*Math.min(stageEarnings,treasureValue)/treasureValue);
            return collected+(outcome==COMPLETE ? 10 : 0);
        }
        boolean swimming() { return airPermille>=0; }
        int bonusSeconds(int index) { return values[19+index]; }
    }
    Progress progress() throws IOException { return new Progress(progress(handle),bonus); }
    /** Top-left world coordinate of a w x h view from the original follow camera. */
    int[] cameraView(int w, int h) throws IOException { return view(handle,w,h); }
    int[] render(int x, int y, int w, int h) throws IOException { return pixels(handle, x, y, w, h); }
    /** Play frames: fills {@code out} (at least w*h ARGB values) without allocating. */
    void renderInto(int x,int y,int w,int h,boolean half,int[] out) throws IOException {
        pixelsInto(handle,x,y,w,h,half,out);
    }
    @Override public void close() { dispose(handle); handle = 0; }

    static native int[] route(byte[] world,GameFolder.Route target) throws IOException;
    static native int[] tgaPixels(byte[] packed) throws IOException;
    static native String[] soundKeys() throws IOException;
    private static native long open(byte[] map, byte[] wrf, GameFolder folder, boolean play, int money, int lives)
            throws IOException;
    private static native int step(long handle, int ticks, int x, int y, boolean jump, boolean boost) throws IOException;
    private static native void respawnAtCheckpoint(long handle) throws IOException;
    private static native void restartLevel(long handle) throws IOException;
    private static native int[] saveState(long handle) throws IOException;
    private static native void restoreState(long handle, int[] data) throws IOException;
    private static native int[] progress(long handle) throws IOException;
    private static native int[] view(long handle, int w, int h) throws IOException;
    private static native String[] keys(long handle) throws IOException;
    private static native void omitDecoration(long handle,String key) throws IOException;
    private static native String[] hints(long handle) throws IOException;
    private static native int[] bonusIcons(long handle) throws IOException;
    private static native void put(long handle, String key, int w, int h, int[] rgb, byte[] mask) throws IOException;
    private static native void putTga(long handle, String key, byte[] tga, byte[] mask) throws IOException;
    private static native int[] world(long handle) throws IOException;
    private static native float[] anchor(long handle) throws IOException;
    private static native int[] pixels(long handle, int x, int y, int w, int h) throws IOException;
    private static native void pixelsInto(long handle,int x,int y,int w,int h,boolean half,int[] out) throws IOException;
    private static native void dispose(long handle);
}

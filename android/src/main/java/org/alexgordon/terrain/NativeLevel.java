package org.alexgordon.terrain;

import java.io.IOException;

/** The activity serializes all calls (including close) on its render worker. */
final class NativeLevel implements AutoCloseable {
    static { System.loadLibrary("alexterrain"); }
    private long handle;

    NativeLevel(byte[] map, byte[] wrf, byte[] ini, byte[] bonus, byte[] checkpoint) throws IOException {
        handle = open(map,wrf,ini,bonus,checkpoint);
    }
    String[] spriteKeys() throws IOException { return keys(handle); }
    void texture(String key, int w, int h, int[] rgb, byte[] mask) throws IOException {
        put(handle, key, w, h, rgb, mask);
    }
    int[] bounds() throws IOException { return world(handle); }
    float[] playerAnchor() throws IOException { return anchor(handle); }
    int advance(int ticks, int direction, boolean jump) throws IOException { return step(handle,ticks,direction,jump); }
    void respawn() throws IOException { respawnAtCheckpoint(handle); }
    int checkpointNumber() throws IOException { return currentCheckpoint(handle); }
    int[] render(int x, int y, int w, int h) throws IOException { return pixels(handle, x, y, w, h); }
    @Override public void close() { dispose(handle); handle = 0; }

    private static native long open(byte[] map, byte[] wrf, byte[] ini, byte[] bonus, byte[] checkpoint) throws IOException;
    private static native int step(long handle, int ticks, int direction, boolean jump) throws IOException;
    private static native void respawnAtCheckpoint(long handle) throws IOException;
    private static native int currentCheckpoint(long handle) throws IOException;
    private static native String[] keys(long handle) throws IOException;
    private static native void put(long handle, String key, int w, int h, int[] rgb, byte[] mask) throws IOException;
    private static native int[] world(long handle) throws IOException;
    private static native float[] anchor(long handle) throws IOException;
    private static native int[] pixels(long handle, int x, int y, int w, int h) throws IOException;
    private static native void dispose(long handle);
}

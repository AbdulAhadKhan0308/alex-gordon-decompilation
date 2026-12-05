package org.alexgordon.terrain;

import java.security.MessageDigest;
import java.util.Arrays;
import java.util.Locale;

final class PairReference {
    static final String ALPHA = "74ec8823477750c999bb2aa750b59861c74557366c5efce819515ed8e9215e7c";

    static void require(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    static void checkAlpha(int[] pixels) throws Exception {
        require(pixels.length == 128*48, "Wrong crop size");
        checkAlpha(pixels,ALPHA);
    }

    private static void checkAlpha(int[] pixels, String expected) throws Exception {
        MessageDigest hash = MessageDigest.getInstance("SHA-256");
        for (int pixel : pixels) hash.update((byte)(pixel >>> 24));
        StringBuilder hex = new StringBuilder();
        for (byte b : hash.digest()) hex.append(String.format(Locale.ROOT,"%02x", b & 255));
        require(expected.contentEquals(hex), "Alpha plane differs: " + hex);
    }

    static int[] check(NativeLevel level) throws Exception {
        require(Arrays.equals(level.bounds(),new int[]{-6400,-1248,12864,1584}), "Unexpected world bounds");
        require(Arrays.equals(level.playerAnchor(),new float[]{-5831,-33}), "Unexpected standing position");
        int[] alex = level.render(-5869,-172,66,80);
        checkAlpha(alex,"24f3e8d1ad65d9848cd742c0f6aa2a4b2acfb0146abcb2263deb688bd43912da");
        int sample = alex[5*66+33];
        require(Math.abs(((sample>>>16)&255)-101)<=4 && Math.abs(((sample>>>8)&255)-46)<=4 &&
                Math.abs((sample&255)-25)<=4,"Wrong stand frame or colors");
        int[] pair = level.render(-1408,-48,128,48);
        checkAlpha(pair);
        // Compare both seam pixels and the center of each tile. Leave room for JPEG codec rounding.
        int[] xs = {32,63,64,96};
        int[] reference = {0xceb3c8,0x9f8988,0xac919d,0xcdb3ca};
        for (int i=0; i<xs.length; i++) {
            int pixel = pair[24*128 + xs[i]];
            for (int shift=0; shift<=16; shift+=8)
                require(Math.abs(((pixel>>>shift)&255)-((reference[i]>>>shift)&255))<=4,
                        "Color or alignment differs at x=" + xs[i]);
        }
        int[] right = level.render(-1344,-48,64,48);
        for (int y=0; y<48; y++) for (int x=0; x<64; x++)
            require(right[y*64+x]==pair[y*128+x+64], "Right tile moved when viewport changed");
        return pair;
    }

    static void checkPlay(NativeLevel level) throws Exception {
        require(Arrays.equals(level.playerAnchor(),new float[]{-5831,-33}),"Unexpected play spawn");
        require(level.checkpointNumber()==0,"A fresh session already has an active checkpoint");
        checkLuckyPixel(level,252,222,160); // First frame of the sleeping sheet.
        level.advance(6,1,true);
        level.respawn();
        require(Arrays.equals(level.playerAnchor(),new float[]{-5831,-57}),"Respawn before a checkpoint must use the MAP start");
        for (int i=0;i<3;i++) level.advance(12,0,false);
        checkLanding(level,-5831,-33);
        int[] before=level.render(-5285,-224,64,64);
        for (int i=0;i<10;i++) level.advance(12,1,false);
        require(Math.abs(level.playerAnchor()[0]+5474.39f)<0.02f,"Incorrect run speed");
        level.advance(1,1,true);
        for (int i=0;i<3;i++) level.advance(12,1,false);
        require(level.playerAnchor()[1]<-210,"Jump did not lift Alex above the first platform");
        require(level.advance(12,1,false)==0,"Coin awarded before contact");
        require(level.advance(12,1,false)==10,"First small coin not collected");
        require(level.advance(12,1,false)==10,"First coin awarded twice");
        int score=level.advance(12,1,false);
        require(level.playerAnchor()[1]==-150 && score==20,"Platform landing/second coin failed: "+score);
        int probe=32*64+16;
        require((before[probe]>>>24)==255 && level.render(-5285,-224,64,64)[probe]==0,
                "Expected visible coin to reveal transparent terrain after pickup");
        for (int i=0;i<5;i++) require(level.advance(12,0,false)==20,"Coin awarded more than once");

        level.respawn();
        require(level.advance(0,0,false)==20,"Retry rolled back score");
        require(level.render(-5285,-224,64,64)[probe]==0,"Retry resurrected a collected coin");
        for (int i=0;i<3;i++) level.advance(12,0,false);
        // Take the upper route from the start. No position overrides: the ordinary jump
        // input must carry Alex through Lucky's trigger while he is still in the air.
        int tick=0;
        for (int launch : new int[]{120,239,337,432,540,630,720,810,900,990,1080,1170,1260}) {
            while (tick<launch) {
                int n=Math.min(12,launch-tick);
                level.advance(n,1,false);
                tick+=n;
            }
            level.advance(1,1,true);
            ++tick;
        }
        while (level.checkpointNumber()==0 && tick<1340) { level.advance(1,1,false); ++tick; }
        require(level.checkpointNumber()==1 && level.playerAnchor()[1]<-513,"Airborne contact did not wake Lucky 1");
        int points=level.advance(11,0,false);
        checkLuckyPixel(level,13,0,0); // Third frame of wake_up; hero is still left of this pixel.
        level.respawn();
        require(Arrays.equals(level.playerAnchor(),new float[]{-1960,-560}),"Retry did not restore Lucky's MAP anchor");
        require(level.advance(0,0,false)==points && level.checkpointNumber()==1,"Checkpoint or score lost on retry");
        for (int i=0;i<3;i++) level.advance(12,0,false);
        checkLanding(level,-1960,-513);
    }

    private static void checkLuckyPixel(NativeLevel level,int r,int g,int b) throws Exception {
        int px=level.render(-1967,-588,1,1)[0];
        require((px>>>24)==255 && Math.abs(((px>>>16)&255)-r)<=4 && Math.abs(((px>>>8)&255)-g)<=4 &&
                Math.abs((px&255)-b)<=4,"Unexpected Lucky sheet, offset or frame: "+Integer.toHexString(px));
    }

    private static void checkLanding(NativeLevel level,int x,int y) throws Exception {
        float[] p=level.playerAnchor();
        require(p[0]==x && Math.abs(p[1]-y)<0.001f,"Wrong landing after respawn: "+Arrays.toString(p));
    }
}

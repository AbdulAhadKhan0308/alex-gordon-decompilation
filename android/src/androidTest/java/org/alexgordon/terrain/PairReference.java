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
        MessageDigest hash = MessageDigest.getInstance("SHA-256");
        for (int pixel : pixels) hash.update((byte)(pixel >>> 24));
        StringBuilder hex = new StringBuilder();
        for (byte b : hash.digest()) hex.append(String.format(Locale.ROOT,"%02x", b & 255));
        require(ALPHA.contentEquals(hex), "Alpha plane differs: " + hex);
    }

    static int[] check(NativeLevel level) throws Exception {
        require(Arrays.equals(level.bounds(),new int[]{-6400,-1248,12864,1584}), "Unexpected world bounds");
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
}

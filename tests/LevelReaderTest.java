import alexgordon.format.LevelReader;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.Arrays;

public final class LevelReaderTest {
    private static byte[] map() {
        ByteBuffer b = ByteBuffer.allocate(255).order(ByteOrder.LITTLE_ENDIAN);
        for (char c : "MAP_V3.0".toCharArray()) b.put((byte) c);
        b.put((byte) 4);
        b.position(201);
        b.putInt(640).putInt(480);
        b.putShort((short) 1).putInt(7).putShort((short) 200).put((byte) 0x7a);
        b.putShort((short) 0).putShort((short) 1).putInt(6).putShort((short) 0);
        b.putShort((short) 1).putInt(6).putShort((short) 1).putInt(7).putShort((short) 2).put((byte) 0);
        return Arrays.copyOf(b.array(), b.position());
    }

    private static void check(boolean condition) {
        if (!condition) throw new AssertionError();
    }

    private interface Read { void run() throws IOException; }

    private static void reject(Read read) throws IOException {
        try { read.run(); } catch (IOException expected) { return; }
        throw new AssertionError("Expected format rejection");
    }

    public static void main(String[] args) throws IOException {
        byte[] good = map();
        LevelReader.MapIndex m = LevelReader.readMap(good);
        check(m.width == 640 && m.height == 480 && m.definitions[0].tag == 200);
        check(m.firstInstanceCount == 0 && m.secondInstanceCount == 1 && m.instances[0].offset == 222);
        check(m.layerDefinitions[0].tag == 1 && m.layerInstances[0].offset + m.layerInstances[0].length == good.length);
        byte[] badRef = good.clone(); badRef[226] = 1;
        reject(() -> LevelReader.readMap(badRef));
        byte[] badSize = good.clone(); Arrays.fill(badSize, 211, 215, (byte) 0xff);
        reject(() -> LevelReader.readMap(badSize));
        reject(() -> LevelReader.readMap(Arrays.copyOf(good, good.length - 1)));
        reject(() -> LevelReader.readMap(Arrays.copyOf(good, good.length + 1)));
        byte[] unknownMap = good.clone(); unknownMap[8] = 5;
        reject(() -> LevelReader.readMap(unknownMap));

        ByteBuffer b = ByteBuffer.allocate(26).order(ByteOrder.LITTLE_ENDIAN);
        b.put((byte) 3).putInt(1).putFloat(-1).putFloat(2).putFloat(2).putFloat(6).putFloat(5).put((byte) 0xff);
        LevelReader.Segment s = LevelReader.readWrf(b.array())[0];
        check(s.x1 == -1 && s.y1 == 2 && s.x2 == 2 && s.y2 == 6 && s.length == 5 && s.tag == 255);
        check(LevelReader.readWrf(new byte[]{3, 0, 0, 0, 0}).length == 0);
        reject(() -> LevelReader.readWrf(Arrays.copyOf(b.array(), 25)));
        reject(() -> LevelReader.readWrf(new byte[]{3, -1, -1, -1, -1}));
        reject(() -> LevelReader.readWrf(new byte[]{4, 0, 0, 0, 0}));
        System.out.println("Synthetic level reader checks passed.");
    }
}

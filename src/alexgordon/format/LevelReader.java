package alexgordon.format;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Reads the MAP envelope and WRF segments used by the Windows release. */
public final class LevelReader {
    private LevelReader() {}

    /** Offset and length include the six-byte record header. Payloads stay in the caller's input. */
    public static final class Block {
        public final int offset, length, tag;

        private Block(int offset, int length, int tag) {
            this.offset = offset;
            this.length = length;
            this.tag = tag;
        }
    }

    public static final class MapIndex {
        public final int width, height, firstInstanceCount, secondInstanceCount;
        public final Block[] definitions, instances, layerDefinitions, layerInstances;

        private MapIndex(int width, int height, Block[] definitions, int first, int second,
                         Block[] instances, Block[] layerDefinitions, Block[] layerInstances) {
            this.width = width;
            this.height = height;
            this.definitions = definitions;
            this.firstInstanceCount = first;
            this.secondInstanceCount = second;
            this.instances = instances;
            this.layerDefinitions = layerDefinitions;
            this.layerInstances = layerInstances;
        }
    }

    public static final class Segment {
        public final float x1, y1, x2, y2, length;
        public final int tag;

        private Segment(ByteBuffer in) {
            x1 = in.getFloat();
            y1 = in.getFloat();
            x2 = in.getFloat();
            y2 = in.getFloat();
            length = in.getFloat();
            tag = in.get() & 255;
        }
    }

    /** Indexes the observed revision 4; does not decode type-specific payloads. */
    public static MapIndex readMap(byte[] bytes) throws IOException {
        ByteBuffer in = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        require(in, 9, "MAP header");
        for (int i = 0; i < 8; i++) {
            if (in.get() != "MAP_V3.0".charAt(i)) throw new IOException("Not a MAP_V3.0 file");
        }
        int revision = in.get() & 255;
        if (revision != 4) throw new IOException("Unsupported MAP revision: " + revision);
        require(in, 64 + 128 + 8, "MAP metadata");
        in.position(in.position() + 64 + 128);
        int width = in.getInt();
        int height = in.getInt();
        int count = count(in);
        require(in, 6 * count, "definition headers");
        Block[] definitions = new Block[count];
        for (int i = 0; i < count; i++) definitions[i] = block(in);

        int first = count(in), second = count(in);
        require(in, 6 * (first + second), "instance headers");
        Block[] instances = new Block[first + second];
        for (int i = 0; i < instances.length; i++) {
            Block entry = block(in);
            if (entry.tag >= count) {
                throw new IOException("Unknown definition index " + entry.tag + " at byte " + entry.offset);
            }
            instances[i] = entry;
        }

        int layers = count(in);
        require(in, 12 * layers, "layer headers");
        Block[] layerDefinitions = new Block[layers], layerInstances = new Block[layers];
        for (int i = 0; i < layers; i++) {
            layerDefinitions[i] = block(in);
            layerInstances[i] = block(in);
        }
        if (in.hasRemaining()) throw new IOException("Unexpected MAP data at byte " + in.position());
        return new MapIndex(width, height, definitions, first, second, instances, layerDefinitions, layerInstances);
    }

    public static Segment[] readWrf(byte[] bytes) throws IOException {
        ByteBuffer in = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        require(in, 5, "WRF header");
        int revision = in.get() & 255;
        if (revision != 3) throw new IOException("Unsupported WRF revision: " + revision);
        long count = in.getInt() & 0xffffffffL;
        if (count * 21 != in.remaining()) throw new IOException("WRF size disagrees with segment count " + count);
        Segment[] segments = new Segment[(int) count];
        for (int i = 0; i < segments.length; i++) segments[i] = new Segment(in);
        return segments;
    }

    private static Block block(ByteBuffer in) throws IOException {
        int start = in.position();
        require(in, 6, "record header");
        long size = in.getInt() & 0xffffffffL;
        int tag = in.getShort() & 65535;
        if (size < 6 || size > in.limit() - start) {
            throw new IOException("Invalid record length " + size + " at byte " + start);
        }
        in.position(start + (int) size);
        return new Block(start, (int) size, tag);
    }

    private static int count(ByteBuffer in) throws IOException {
        require(in, 2, "record count");
        return in.getShort() & 65535;
    }

    private static void require(ByteBuffer in, int size, String field) throws IOException {
        if (in.remaining() < size) throw new IOException("Truncated " + field + " at byte " + in.position());
    }
}

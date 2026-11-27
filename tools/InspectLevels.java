import alexgordon.format.LevelReader;
import java.io.IOException;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;

/** Desktop-only validation utility. Run against the installation's data/maps directory. */
public final class InspectLevels {
    public static void main(String[] args) throws IOException {
        if (args.length != 1) throw new IllegalArgumentException("Usage: InspectLevels <maps directory>");
        Path dir = Paths.get(args[0]);
        long files = 0, definitions = 0, instances = 0, layers = 0, segments = 0;
        double maxError = 0;
        try (DirectoryStream<Path> maps = Files.newDirectoryStream(dir, "*.map")) {
            for (Path map : maps) {
                String name = map.getFileName().toString();
                Path wrf = map.resolveSibling(name.substring(0, name.length() - 4) + ".wrf");
                LevelReader.MapIndex index;
                LevelReader.Segment[] geometry;
                try {
                    index = LevelReader.readMap(Files.readAllBytes(map));
                    geometry = LevelReader.readWrf(Files.readAllBytes(wrf));
                } catch (IOException e) {
                    throw new IOException("Could not inspect the level pair for " + name, e);
                }
                for (LevelReader.Segment s : geometry) {
                    double distance = Math.hypot((double) s.x2 - s.x1, (double) s.y2 - s.y1);
                    double error = Math.abs(distance - s.length);
                    if (!Double.isFinite(error)) throw new IOException("Non-finite geometry in " + wrf);
                    maxError = Math.max(maxError, error);
                }
                files++;
                definitions += index.definitions.length;
                instances += index.instances.length;
                layers += index.layerInstances.length;
                segments += geometry.length;
                System.out.printf("%s: %dx%d, %d definitions, %d instances, %d layers, %d segments%n",
                    name, index.width, index.height, index.definitions.length, index.instances.length,
                    index.layerInstances.length, geometry.length);
            }
        }
        if (files == 0) throw new IOException("No .map files in " + dir);
        System.out.printf("Total: %d pairs, %d definitions, %d instances, %d layers, %d segments%n",
            files, definitions, instances, layers, segments);
        System.out.println("Maximum absolute WRF segment length error: " + maxError);
    }
}

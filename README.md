# Alex Gordon level formats and terrain renderer

The Android viewer and Windows terrain tool draw the first level's static
terrain from your own game files. They use the same C++ code. A separate Java
reader checks the level format; it is not part of the Android app. This is a
terrain viewer, not a playable game.

This repository tracks source, tests, and the Gradle wrapper. Build products
and rendered images stay local; supply the original game data separately.

| Folder | What it does |
| --- | --- |
| [terrain-core/](terrain-core/) | Shared C++ library: reads maps and draws terrain for both Windows and Android. |
| [android/](android/) | Phone app: chooses the game folder, calls the shared library, and displays the result. |
| [windows-terrain-tool/](windows-terrain-tool/) | Windows command-line program: `inspect` prints counts; `render` saves a PNG using the shared library. |
| [java-reference-reader/](java-reference-reader/) | Independent Java map reader and its `InspectLevels` command. Reports counts for comparison; does not draw. |
| [tests/](tests/) | Checks the readers and renderer. Android device checks live in [android/src/androidTest/](android/src/androidTest/). |
| `build/` | Local build outputs and test dependencies, not source. The Android APK is built under `android/build/`. |

## Android: view level 1 and drag to pan

The [Android viewer](android/) reads the original map and JPEG/TGA textures
from a folder you choose. It links the same C++17 `terrain_core` through
[JNI](android/src/main/cpp/terrain_jni.cpp); it does not load the desktop PNGs.
The app needs Android 8.0+ and an `arm64-v8a` phone or `x86_64` emulator.

1. Open `android` in Android Studio. In SDK Manager, review Google's SDK
   license and install Android SDK Platform 36, Build Tools 36.0.0,
   Platform Tools, NDK **28.2.13676358**, and CMake **3.31.6**.
   For terminal builds set `ANDROID_HOME` to that SDK, or let Android Studio
   create `android/local.properties`. The Gradle wrapper pins Gradle 9.1.0.
2. From the repository root in PowerShell:
   ```powershell
   .\android\gradlew.bat -p android assembleDebug
   # With your own USB-debugging-enabled phone or emulator connected:
   .\android\gradlew.bat -p android installDebug
   ```
   The APK output directory is `android\build\outputs\apk\debug`.
3. Copy your own game's `data` folder to **Documents\AlexGordon\data** on the
   device. For just level 1 you need only this subset, with directories intact:
   ```text
   data
     maps\map1-1.map
     design1\ground_texture.jpg
     design1\tiles\    (copy the whole tiles folder, including underscore masks)
   ```
4. Open **Alex Gordon Terrain**, tap **Choose data folder**, and select
   **data** itself (not `maps`, `tiles`, or the installation root). Drag the
   terrain to pan. **Tile pair** centers the two reference tiles again.
   The app remembers only the selected tree URI. It requests no broad
   storage or network permissions and bundles no game assets.

The [document reader](android/src/main/java/org/alexgordon/terrain/GameFolder.java)
enumerates provider IDs rather than assuming a URI is a filesystem path.
It decodes each unique JPEG once using Android's `BitmapFactory`; the C++
core applies the corresponding grayscale TGA mask. The viewer renders
bounded viewports on a worker, leaving a margin to make dragging responsive.
It does not allocate a full 12,864-pixel-wide mobile texture.

**Device verification:** choose the original data folder once and wait for
the terrain to appear, then run:

```powershell
.\android\gradlew.bat -p android installDebugAndroidTest
adb shell am instrument -w org.alexgordon.terrain.test/org.alexgordon.terrain.TerrainCheck
```

The [device check](android/src/androidTest/java/org/alexgordon/terrain/TerrainCheck.java)
reopens the selected tree, renders the reference pair anchored at
`(-1376,-24)` and `(-1312,-24)`, checks the seam and colors, and checks **all
6,144 alpha values** after conversion to an Android bitmap. It also sends a
drag to the running viewer. Expected alpha SHA-256 (row-major, one byte per
pixel): `74ec8823477750c999bb2aa750b59861c74557366c5efce819515ed8e9215e7c`.
A desktop JVM/Android framework simulation is a separate check; it does not
prove the APK ran on a phone.

**Host verification without the Google SDK:** the [Android framework test](tests/android-host/)
uses Robolectric API 35, native graphics, a local test document provider, the
production Java classes and the production JNI source built for the desktop.
It exercises folder lookup, JPEG decoding, the reference crop, Android bitmap
drawing, dragging and recentering. Set `JAVA_HOME`, use a JDK supported by
Gradle 9.1, and run from the root (CMake, Ninja and a C++ compiler on `PATH`):

```powershell
cmake -S . -B build\android-jni-cmake -G Ninja -DTERRAIN_HOST_JNI=ON -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build\android-jni-cmake --target alexterrain
.\android\gradlew.bat -p tests\android-host test '-PterrainData=C:\Program Files (x86)\ToomkyGames.com\Alex Gordon\data'
```

## Render the first level (Windows)

After building (instructions below), run `build\terrain\terrain.exe` from PowerShell:

```powershell
$data = 'C:\Program Files (x86)\ToomkyGames.com\Alex Gordon\data'
$map = Join-Path $data 'maps\map1-1.map'
$tool = '.\build\terrain\terrain.exe'
& $tool render $data $map .\build\terrain\map1-1-terrain.png
& $tool render $data $map .\build\terrain\map1-1-adjacent.png -1408 -48 128 48
& $tool inspect "$data\maps"
```

The first PNG contains both terrain layers at native scale on a transparent
background. The optional last four arguments select a world-space viewport
(`left top width height`). No artwork is embedded in the executable. Keep
rendered images local unless you have permission to redistribute them.

To build from source with a C++17 compiler and CMake:

```powershell
cmake -S . -B build\terrain -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build\terrain
ctest --test-dir build\terrain --output-on-failure
```

[terrain_core](terrain-core/terrain.hpp) has no Windows, Java or graphics-library
dependency. [The Windows CLI](windows-terrain-tool/terrain_win.cpp) supplies filesystem I/O,
JPEG decoding and PNG output through GDI+. The Android viewer uses a different
platform adapter without changing the renderer.

### What the native renderer reconstructs

- The MAP/WRF reader validates record boundaries without fixed per-level
  offsets. Within `tiles` and `tiles_border`, the layer's **one-based** member
  list selects the instance; the instance's **zero-based** tag selects its
  definition. This preserves layer/member order. In `map1-1` that is **2,862**
  instances (2,418 + 444), including **1,795** ground-fill instances whose
  sprite is outside the `tiles` directory, and **20** distinct texture keys.
- For type 200 the definition provides the logical sprite path (property 12),
  flip/repeat flags and four opacity factors. The instance supplies four corner
  colors, its layer name, X/Y (39/40), local offsets (41/42), size (43/44) and
  rotation (45). This terrain pass supports the unrotated quads used in level 1.
- In this level a key ending in `.TGA` resolves to a JPEG color plane with the
  same stem and, if present, an 8-bit grayscale `_stem.tga` alpha plane.
  Without a mask the texture starts opaque. The renderer respects TGA row
  origin, per-corner tint, opacity, local offsets, mirrors and world-aligned
  texture repeats. Input assets are read-only.

### Comparison with the Windows release

The [integration check](tests/check_terrain.py) compiles the unchanged Java
reader, compares **every per-file result** with C++, and regenerates both PNGs.
It then replays three short math/byte-copy blocks from the SHA-256-pinned
Windows executable in an offline x86 emulator. It does **not** launch the
game, attach to another process, or use a screenshot.

| Check | Verified result for this build |
| --- | --- |
| Dimensions, definition/instance/layer/segment counts | 51/51 MAP/WRF pairs agree with Java |
| World positions and offsets | Anchors `(-1376,-24)` and `(-1312,-24)` give left edges `-1408` and `-1344`, both at `y=-48`; no gap or overlap |
| Transparency | All 6,144 crop alpha values agree with the original mask transfer and vertex-opacity arithmetic followed by normalized modulation: 206 clear, 226 feathered, 5,712 at alpha 253 |
| Full terrain | 12,864 x 1,584 at world origin `(-6400,-1248)`; the corresponding 128 x 48 region is RGBA-identical to the separate two-tile render |

Relevant Windows addresses: `0x4079AB` (unrotated corners), `0x4085DB`
(per-corner alpha product, shifted by 8), `0x58991F` (matching mask/color
dimensions and alpha transfer). REA's image resolver evidence is
`ev_6486a4218dae04e64902384f91924fe2e88933b4a29e8fd6505e924e691e78c3`.
The check independently decodes the shipped mask and spot-checks RGB from the
shipped JPEG. It does **not** establish a pixel match with a live Direct3D
frame: camera, other layers, game-wide lighting, filtering and final display
blending are outside this terrain-only preview.

To repeat the integration check, set `JAVA_HOME` to your JDK and install
`Pillow` and `unicorn` into a local Python environment (test-only).
With the build-local packages already installed on this PC:

```powershell
$env:PYTHONPATH = (Resolve-Path .\build\reference-deps).Path
py .\tests\check_terrain.py 'C:\Program Files (x86)\ToomkyGames.com\Alex Gordon' .\build\terrain
```

## Inspect levels with the Java reference reader

From this folder in PowerShell, using the installed JDK:

```powershell
$java = Join-Path $env:JAVA_HOME 'bin\java.exe'
& $java -cp '.\build\level-reader' InspectLevels 'C:\Program Files (x86)\ToomkyGames.com\Alex Gordon\data\maps'
```

The locally built `build\level-reader.jar` contains just the
reader, not the inspector or tests. `LevelReader.readMap(bytes)` returns block
offsets, lengths, and tags into the caller's original bytes.
`LevelReader.readWrf(bytes)` returns segments and preserves their raw tags.
Unknown revisions and inconsistent record boundaries raise `IOException`.

To rebuild from source and run the synthetic tests:

```powershell
$out = '.\build\level-reader'
New-Item -ItemType Directory -Force $out | Out-Null
& "$env:JAVA_HOME\bin\javac.exe" --release 8 -d $out .\java-reference-reader\alexgordon\format\LevelReader.java .\java-reference-reader\InspectLevels.java .\tests\LevelReaderTest.java
& "$env:JAVA_HOME\bin\java.exe" -cp $out LevelReaderTest
& "$env:JAVA_HOME\bin\jar.exe" --create --file .\build\level-reader.jar -C $out alexgordon
```

## File formats

All numeric fields below are little-endian. The supported combination is MAP
revision `4` following the literal `MAP_V3.0`, and WRF revision `3`.

| MAP v4 section, in order | Contents |
| --- | --- |
| Header | 8-byte magic `MAP_V3.0`, 1-byte revision, 64 bytes of metadata |
| Body header | 128-byte field, then two 32-bit map dimensions |
| Definitions | 16-bit count, followed by that many blocks |
| Instances | Two 16-bit counts, followed by their combined number of blocks. Each block's tag indexes the definitions, starting at zero. |
| Layers | 16-bit count, followed by one **pair** of blocks per layer |

Every block starts with its total 32-bit byte length (including the header)
and a 16-bit tag. The rest is type-specific. Block boundaries, instance
references, and end-of-file alignment were checked on all 51 pairs; payload
meanings and gameplay behavior have not been reconstructed. The two dimensions
agree with the span of the first four WRF segments on all 50 numbered maps.
The world map reports width `3899`, versus a segment span of `3898`.

WRF starts with a 1-byte revision and 32-bit segment count. Each on-disk
segment is **21 bytes**: `x1, y1, x2, y2, length` as five IEEE-754 binary32
values, then a one-byte tag. The Windows reader expands this to 24 bytes in
memory. The interpretation of the coordinates and length is corroborated by
the endpoints of all 8,534 segments; the meanings of tags `0,1,2,3,6,7,8,9`
are not established.

## Decompilation evidence

REA 6.10.1 / Ghidra 12.2, static analysis of x86 `Game.exe`, SHA-256
`10bd494db5d1272e60f063f937c98f688976abb59c94c8cc5eab0a3947b07749`.
These are virtual addresses for this build, not original function names.

| Address | Observation | REA evidence ID |
| --- | --- | --- |
| `0x4040f0` | Derives the companion filename by replacing `.map` with `.wrf`. The WRF literal occurs inside an instruction, not a standalone string. | `ev_73920c2dc99107285abcac0ec81a891d8ee222438939e745bafa9b2b91e49c60`, `ev_19fb15b57cb46b35d5d1116ab79c617cfc0d6451036098dff4a9b9d3efe9a28b` |
| `0x4045e0` | Reads the count at byte 1 and walks the packed WRF records starting at byte 5. | `ev_c056b828955995bdae1de49d8570e57dddeb1603e3dad072712229ecbf7f001c` |
| `0x40ab30` | Checks the eight-byte magic, consumes 64 extra bytes for a revision greater than 3, and dispatches the MAP body reader. | `ev_4f256d15fc1f083aba3ceb59425b0ccd1a6e35f40191ce92fcaeed9ccc4edac3` |
| `0x40b1d0` | Walks the definition and instance tables and the paired layer records. | `ev_09d129aebc416c0c1bd11fadf3c2a4b1afa42331ca2e23c4922a7a4e40013d05` |

Ghidra marks a cleanup call non-returning in some routines; these observations
use the reads before that call and do not rely on its inferred control flow.
The Java format-reader checks did not execute game code.

| Installed corpus | Result |
| --- | ---: |
| MAP/WRF pairs | 51 |
| Definition blocks | 6,043 |
| Instance blocks | 311,049 |
| Layer pairs | 1,640 |
| WRF segments | 8,534 |
| Largest absolute difference between stored and computed segment length | 0.00002823 |

For a reproducible spot check, `map1-1` indexes as `12800 x 3000`, with 128
definitions, 3,524 instances, 39 layers, and 124 segments. The static terrain
subset is described above; player movement, enemies, and camera behavior have
not been reconstructed.

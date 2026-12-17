# Alex Gordon level formats and terrain renderer

The Android app has a full-screen level player and a terrain inspector: run, jump,
swim, climb ropes, ride lifts, collect items, wake Lucky to set a checkpoint,
and finish at the exit door or complete a timed treasure challenge. It uses the original files
you select, not bundled artwork. The Windows inspector and Android use the
same C++ core. With a complete data folder, Android also has a home menu,
player profiles, story playback, a travel map and a persistent island shop.
The Java reference reader is for verification only.
Input-only replays cover all 35 campaign levels and 15 bonus courses in the
tested data set. Reaching a clear is not a test of every mechanic or a 100% pickup run.

This repository tracks source, tests, and the Gradle wrapper. Build products
and rendered images stay local; supply the original game data separately.

| Folder | What it does |
| --- | --- |
| [terrain-core/](terrain-core/) | Shared C++ library: reads maps, draws the level and its actors, and runs the Play-mode tick (movement, coins, checkpoints, turtles, the exit). |
| [android/](android/) | Phone app: chooses the game folder, calls the shared library, and displays the result. |
| [windows-terrain-tool/](windows-terrain-tool/) | Windows command-line program: `inspect` prints counts, `render`/`player`/`scene` write previews, `trace` replays movement input, `play` runs scripted gameplay and saves frames. |
| [java-reference-reader/](java-reference-reader/) | Independent Java map reader and its `InspectLevels` command. Reports counts for comparison; does not draw. |
| [tests/](tests/) | Checks the readers and renderer. Android device checks live in [android/src/androidTest/](android/src/androidTest/). |
| `build/` | Local build outputs and test dependencies, not source. The Android APK is built under `android/build/`. |

## Research agents

Select either agent in a new local Copilot chat, or ask the main chat to
delegate one question to each in parallel:

| Agent | Example assignment |
| --- | --- |
| [gameplay-researcher](.github/agents/gameplay-researcher.agent.md) | "Observe the first turtle: what changes after a side hit versus a stomp?" |
| [gameplay-researcher](.github/agents/gameplay-researcher.agent.md), with footage | "In my longplay video, what is on screen in level 1 that the port does not draw yet?" |
| [file-researcher](.github/agents/file-researcher.agent.md) | "Trace the turtle's contact handler and identify the condition that separates those outcomes." |

Only the gameplay researcher controls the Windows game, with Computer Use
enabled. It can use the current player profile. It can also study a gameplay
video you name: it extracts timestamped stills into the ignored `build\footage\`
folder and renders the same spot with `terrain scene` for a side-by-side
comparison. If neither is available, have the main chat perform the scenario. The file researcher uses
local assets and, when needed, the configured `rea` MCP server. The main chat
compares both reports, implements the feature, and runs the Android checks.
These profiles do not start background processes or change any permissions.

## Android: inspect or play local levels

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
   If you use VS Code, open the repository root and build `assembleDebug` once.
   C/C++ IntelliSense uses the generated ARM64 compile commands to find the
   Android NDK headers, including `jni.h`.
3. Copy your own game's **entire** `data` folder to **Documents\AlexGordon\data**
   on the device. If upgrading from the inspector build, include `Resources.xml`,
   `maps\map.map`, `design0`, `story`, `tutorial`, `shop` and the full `images`
   tree (including `menu`, `buttons`, `font`, `map` and `win`) as well as the
   numbered levels, scenery, objects and effects. Do not flatten the directories
   or drop files beginning with `_`; these are often masks.

   For just the level 1 **inspector**, the smaller subset below still works:
   ```text
   data
     maps\map1-1.map
     maps\map1-1.wrf
     design1\ground_texture.jpg
     design1\tiles\    (copy the whole tiles folder, including underscore masks)
     objects\hero\cat.ini
     objects\hero\normal\idle1.jpg
     objects\hero\normal\_idle1.tga
   ```
4. Open **Alex Gordon Terrain**, tap **Choose data folder**, and select
   **data** itself (not `maps`, `tiles`, or the installation root). With the
   full folder the app opens the illustrated title and **home menu**. Use
   **Choose a player** for a new profile or **Play** to start or resume.
   [Story playback](android/src/main/java/org/alexgordon/terrain/StoryScreen.java)
   reads the 21 prologue scenes, world introductions, five amulet interludes
   and epilogue from the folder. Tap to advance, use **Skip** to finish a
   sequence, and tap **Tap to play** when a level has loaded. The loading
   screen uses that world's illustration, the stage's tip and actual texture
   progress. Story and loading time don't count against a level timer.

   **Options > Viewer** opens the inspector. Folders without menu art open
   the inspector directly. Drag to pan; **Alex** returns to his spawn and
   **Tile pair** centers the original terrain check. Old terrain-only folders
   without the WRF still work and display a notice. If adding player data,
   copy all four extra files above, then reselect the folder.
   The app remembers the selected tree URI and keeps its saves in private app storage. It requests no broad
   storage or network permissions and bundles no game assets.
5. If starting with just the inspector files, **Play level 1** also needs:
   - Under `objects\hero\normal`: `run`, `jump_up`, `jump_down`, `idle3_in`
     (the hit pose), `death`, `victory`, `jump2`, `swim`, `water_idle` and `water_idle_in`, each as a `.jpg` plus its
     corresponding `_<name>.tga` mask.
   - Under `objects\bonus`: `bonus.ini` and the `coin_small`, `coin_big`, `life`, `hit` and
     `superstar` sheets, each as a `.jpg` and its `_<name>.tga` mask.
   - Under `images\gamemenu`: `score.gif`, `stars.jpg`, `downitams_left.jpg`,
     `downitams_right.jpg` and `heart.gif`, each with its `_<name>` mask.
     Include `oxigen_empty.jpg`, `_oxigen_empty.gif`, `oxigen_full.jpg` and
     `_oxygen_full.gif` (the spellings differ), `tutwindow.gif` and its mask.
     Timed stages use `time.jpg` and collection stages use `treasures.jpg`, with their masks.
     For temporary bonuses also include `bonus_board.jpg` with its mask and the `stage_name` font.
     Under `shop`: `menu_botton.jpg` and `_menu_botton.gif`. Under `images\font`:
     `PosterBodoniBT` and `stage`, each as `.txt`, `.gif` and `_<name>.gif`.
   - Copy `Resources.xml` and these folders whole: `objects\checkpoint`, `objects\turtle`,
     `objects\tutorial`, `objects\entrance` and `fx` (the water caustics and the exit's TGA-only art).
   - For the scenery, copy these folders: `design1\water`, `design1\decor`,
     `design2\decor`, `design3\decor`, `design6\decor` and `objects\other`.
   - For 1-2 include `maps\map1-2.map`, `maps\map1-2.wrf`, `design3\rope.jpg`,
     `design3\_rope.tga`, the full `objects\hero\normal` and `objects\bonus` folders,
     and the evening scenery in the folders above. Prefer copying `data` in
     full, including `maps\map.map` for the main campaign order.

   Drag the left **movement pad** to steer, including diagonally. Release
   it to stop. Hold right with your left thumb and press **Jump** with your
   right; the jump starts on press, not release. With just a mouse or one
   finger, slide up diagonally from a horizontal run to jump. Return to
   horizontal and flick up again for a second jump. In water and on ropes,
   dragging up steers instead of jumping. Play fills the whole display in
   portrait and landscape. The translucent pad and action buttons sit over
   the scene, brighten on press and disappear at the result banner. The
   inspector toolbar and separate control gutters are not part of gameplay.
   In water steer with the pad,
   hold **Boost** (Ctrl) to swim faster, and use **Jump** near the surface
   to leave the water. Boosting into fish defeats them. Bubble springs restore
   air in submerged stages. Climb a vertical rope with **Up/Down**, swing with
   **Left/Right**, and jump off. Use **Down** to release a horizontal rope.
   Use **Down** to drop through one-way ledges. Jump repeatedly inside a
   narrow shaft to climb, or on weak tiles to break through.
   Jump on boxes to break them, push a barrel into enemies or jump onto it
   and steer to ride. Wait for a press to lift before running underneath.
   Jump into a rotating barrel, then tap **Jump** when it points in the
   direction you want to go. Hold **Boost** on land to tiptoe past sleeping guards.
   Touch a sleeping Lucky to wake him and
   set your checkpoint. Land on a turtle to stun it and scatter coins; touching
   one from the side costs a heart. With no hearts left Alex loses a life and
   restarts at the last Lucky with four hearts; the third lost life ends the game.
   Walking into the stone door at the end raises the flag, opens the crystal
   gate and shows **LEVEL COMPLETE!**. Tap the game or press Jump to see the
   money, collectibles, secrets, defeated enemies and elapsed time, then
   choose **Next**, **Replay** or **Menu**. With the full folder, **Next** leads
   to the island on the first visit or to the world map. The last main stage
   has a **You won!** banner, epilogue and victory screen.
   In a collection challenge, collect the
   target number of treasures and visit all secret areas before time runs out.
   The timer reads `MM:SS`; active boosts have individual countdowns.
   Tap **MENU** or use Android Back to pause. Choose **Resume**, **Respawn**,
   **Replay**, **Levels**, **Options**, **Island**, **Viewer** or **Home**.
   With `music` and `sound` from your local data tree, **Options** has
   independent **Music**, **Sound effects** and **Penguin voice** switches.
   The optional guide greeting is off by default; when enabled, each guide
   chirps on the first approach in a level run, not on every hint redraw.
   Both folders are optional; audio files are not included in either APK.
   After **GAME OVER!** or **TRY AGAIN!**, tap to retry. **Respawn** returns Alex to the last
   Lucky without costing a life. Money, coins, and level stars are kept across
   respawns. After **Time is up!**, tap for the bonus results or replay.
   **Options > Choose data folder** on the home screen changes the data tree.
6. The app saves when you reach a checkpoint, gain or lose a life, complete
   a level, open **MENU** or **Levels**, switch to Viewer or leave the app.
   Tap **Play**, then **Continue** to resume the most recently played level
   at the last checkpoint (or stage start) with your inventory. Returning
   after completion reopens the cleared stage so you can select **Next**.
   Each installed level has its own slot per player and data folder. The default
   player retains earlier checkpoint keys. **MENU > Levels** lists saved
   and cleared stages; select one and tap **Continue** to return to it after
   a bonus course. **Start level** starts that stage fresh. **New game**
   starts at 1-1. **Replay** resets the current stage. A failed challenge
   restarts with its original time and inventory. A save cannot be loaded over
   changed MAP/WRF files. The original game folder is never written to.

### World map and island

- From **Play > Map** with a save, or **Island > Map**, tap a marker or use
  the arrows, then choose **Play**. The [map](android/src/main/java/org/alexgordon/terrain/TravelScreen.java)
  shows campaign stars, bonus results and the spendable balance. Clearing the
  preceding main stage opens the next main stage and its intervening bonus
  stops. The optional courses do not block the next world. Previously saved
  courses remain accessible.
- The tested tree has one free and two 30-star bonus stops per world.
  Confirm a purchase once; reopening that stop never charges twice. A full
  collection challenge pays 30 stars. For treasure doors and timeouts the
  port estimates partial rewards from collected value and whether Alex reached
  the exit. Only improvements over previous bests add money and stars.
- **Island** opens four upgrade paths: house, garden, boat and terrace. The
  next price comes from each sprite's `_iCost` in `Resources.xml` (`mnShop`):
  3,000, 9,000, 15,000, 21,000 and 27,000 in this release. Confirm **Buy**
  to spend saved money. The [save](android/src/main/java/org/alexgordon/terrain/PlaySave.java)
  records purchases, stage bests and balances per profile. Spending does not
  erase high scores or duplicate earnings when a checkpoint is restored.

### Controller and emulator playtesting

| Action | Keyboard | Android gamepad |
| --- | --- | --- |
| Steer / swim / climb | WASD or arrow keys | Left stick or D-pad |
| Jump / jump again / release a rope | Space | A |
| Swim boost / tiptoe | Hold Ctrl | Hold X, RB or RT |
| Pause / resume | P | Start |

For a physical phone, pair your gamepad directly with Android. For the
Windows emulator, focus the emulator window and try **D + Space** first.
If a gamepad connected to Windows isn't visible to the guest, use
[scrcpy gamepad forwarding](https://github.com/Genymobile/scrcpy/blob/master/doc/gamepad.md)
when the guest supports UHID. With the emulator already running:

```powershell
adb devices
scrcpy -s emulator-5586 --gamepad=uhid
```

Use the actual serial from `adb devices`. For keyboard-only forwarding, a
Windows key mapper can send WASD, Space, Ctrl and P instead. If your AVD
doesn't accept held keys, enable keyboard input in its hardware profile.

For a hands-on check, try 1-1 for running jumps, two jumps, steering while
boosting, surfacing and returning from pause. In 1-2 stop midway across
the horizontal rope, reverse, then jump off and try the diagonal slide.
Unplug the controller while holding a direction: the character should stop.
Check both phone orientations on a real touchscreen for thumb reach.

The [document reader](android/src/main/java/org/alexgordon/terrain/GameFolder.java)
enumerates provider IDs rather than assuming a URI is a filesystem path.
It decodes each unique JPEG once using Android's `BitmapFactory`; the C++
core applies the corresponding grayscale TGA mask. The viewer renders
bounded viewports on a worker, leaving a margin to make dragging responsive.
It does not allocate a full 12,864-pixel-wide mobile texture.

Play draws each frame in software in the shared C++ core, so CMake compiles it with
`-O2` even in the debug APK (Android's debug default has no optimization and ran at
about 25 fps). Fused multiply-add is turned off so phones draw the same pixels as
the x86 tests. Play reuses two frame buffers and bitmaps. A 2340 x 1080 phone
normally shows about 1200 x 554 world units; smaller maps constrain the camera.
After sustained slow software draws the renderer samples every other row and
column, keeping the same field of view, HUD, input and 10 ms simulation ticks.
The previous 60 fps observation was for the smaller inspector-era layout,
not a guarantee for full-screen play on an emulator or physical phone.

**Device verification:** supply both 1-1 and 1-2, choose the data folder once
and wait for Home or the inspector. Dismiss Android's one-time full-screen
hint if present, then run:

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
It also runs right from spawn, jumps onto the platform at `y=-150`, and
verifies two small coins at `x=-5253` and `-5197` award 10 points each, once.
It retries from the start, takes the upper platforms to Lucky 1 (the sixth jump
lands on the first turtle, and the later jumps allow for the rebound), checks pixels
from the sleep/wake sheets, retries at `(-1960,-560)` and lands at `y=-513`.
From there it hops over the second turtle to the shelf holding the star at `(-543,-613)`, checks the
HUD numeral and retries without collecting it twice. It then runs into that
turtle's side and expects exactly one lost heart. The final checks play from spawn
through both pools and the exit, check the real completion banner, transfer the
inventory into 1-2, then cross the vertical, horizontal and diagonal ropes and
finish at its door. When 1-3 is installed, the check plays that stage through the
springboards and double jumps to its exit too. No debug positioning or forced victories are used. A desktop
JVM/Android framework simulation is a separate check; it does not prove the
APK ran on a phone.

For the **full run**, supply the whole local data tree, including `maps\map.map`,
and use the same installed test APK with:

```powershell
adb shell am instrument -w -e courses all org.alexgordon.terrain.test/org.alexgordon.terrain.TerrainCheck
```

After the first three stage checks, [the remaining routes](android/src/androidTest/assets/courses.txt)
follow the main route through 5-10 with money and lives carried over. They check
completion again after saving, restarting and restoring, then play the 15
bonus courses individually. These runs use test-only preferences, not the
player's save. Each line is a level ID followed by 10 ms tick counts with
optional `L/R`, `U/D`, `J` (jump on the first tick) and `B` (hold boost).
For example `160RDB` swims down-right with boost for 1.6 seconds. There are no
position commands. Expect `result=PASS`, `50 clears: 35 campaign, 15 bonus
(10 collection)` and `INSTRUMENTATION_CODE: -1`. This exercises the actual
simulation in accelerated input batches, not every display frame or touch gesture.
The device check also dispatches pad drags, a two-finger running jump, a
single-pointer flick, cancellation, and simulated stick and button events
to the live [mobile controls](android/src/main/java/org/alexgordon/terrain/PlayDeck.java).
For a shorter check use `-e controls true` instead of `-e courses all`.
With both Ogg folders present, add `-e audio true` before the instrumentation
component to test music, a gameplay effect, pause/resume and the optional
guide voice using isolated test settings. These checks use Android events
and audio APIs, not a physical gamepad or microphone.

For a **touch-driven screen check**, use the complete folder on an unlocked
test device that permits rotation. This also runs all 50 input replays:

```powershell
adb shell am instrument -w -e courses all -e journey true -e audio true org.alexgordon.terrain.test/org.alexgordon.terrain.TerrainCheck
```

Look for `result=PASS: home, viewer`, `50 clears`, `journey:` through
`island, ending` and code `-1`. The journey uses an isolated profile, taps
through the opening, checks portrait and landscape bounds and samples both
edges of a device screenshot for scenery. It reopens real input-replay
clears to test the results, amulet, map, star purchase, island purchase and
ending without replaying hours of animations. `window fps` is a short frame
callback sample while holding Right, not a full campaign benchmark.

**Host verification without the Google SDK:** the [Android framework test](tests/android-host/)
uses Robolectric API 35, native graphics, a local test document provider, the
production Java classes and the production JNI source built for the desktop.
It exercises folder lookup, JPEG decoding, the reference crop, Android bitmap
drawing, dragging and recentering, both control layouts, partial data fallback,
story and amulet resources, timeouts, profile isolation, purchases and a
pause-to-viewer round trip without audio. It draws each installed stage and runs
the same full replay when all 50 are installed. Set `JAVA_HOME`, use a JDK supported by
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
& $tool player $data $map .\build\terrain\level1-start.png -6040 -225 420 300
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

### Alex at the first spawn

The [standing-player code](terrain-core/player.cpp) finds the type-1001
instance (the map's `undefined.tga` is **not** Alex). Level 1's marker is
at `(-5831,-57)`. The ordinary `[stand]` entry of `objects/hero/cat.ini`
selects a vertical strip of ten frames. Its first 66 x 145 frame is drawn
with offsets `(-38,-139)`; the default contact box is `(-20,-130,40,130)`.
The box bottom, rather than the last nontransparent boot pixel, is the foot.

The shared core reconstructs the settled result for a stationary character
on the first flat solid floor below that box. The support at spawn is WRF
segment 7 (zero-based), from `(-6016,-33)` to `(-4928,-33)`, tag 3. Rest is
`(-5831,-33)`, so the artwork begins at `(-5869,-172)`. The inspector shows
the first standing frame; Play advances the animation and moves the character.
The opening fall, original camera and lighting are not reproduced.

[The player comparison](tests/check_player.py) replays the original Windows
marker save/restore, animation layout, body construction, segment contact test,
contact response, hero callback and position integration in isolated x86 memory.
It supplies a controlled downward displacement, tries the level's actual WRF
segments without the engine's grid optimization, then applies another downward
contact to verify the feet stay put. It compares the rendered frame against
the original local color sheet and mask over the terrain. This is a comparison
to the Windows code, not a screenshot of a running Windows game.

Useful REA evidence: type lookup `0x40b180`
(`ev_6011a19cd8dca4bcf352b257cfea94d4506f2165f930f51037cd697fcc78cbdb`),
hero collision dispatch `0x414100`
(`ev_f13aaa3a5edaa37bc045f9492af0b3bfa28b4e8b8184fcde43363f764cb14127`),
contact commit `0x414540`
(`ev_4a6341bbb736deee87031b4c58bd1d75c1400327d2b8fe14ab891ec5c1703c96`).

### Play-mode reconstruction and remaining gaps

- [Movement](terrain-core/movement.cpp) advances in fixed 10 ms ticks independent of
  viewport redraw. The dry-ground digital branch (`0x4131d0`) applies drag, resets
  horizontal velocity when the input changes, then accelerates up to 3 world units/tick.
  Normal jump (`0x41bf70`) uses an initial impulse and 50 decreasing thrust ticks,
  not a constant guessed launch velocity. WRF solids stop movement; one-way platforms
  can be crossed from below. The mobile touch layout, sampled pickup
  overlap and swept-box solver are port implementations, not recovered source.
- Slopes: the original narrow phase (`0x4389c0`, replayed in the same emulator harness)
  reports a solid line the box already overlaps with `t = -depth` along the line's
  outward normal, at any depth, and the response (`0x4399f0`) moves the hero back out.
  The port does the same before sweeping, treats overlaps under 0.002 px as touching,
  and ignores hits approaching slower than 0.0001 px/tick. An earlier time-based
  tolerance let float rounding drop Alex through level 1's 37-degree slopes or freeze
  him on them. The response routine (`0x4394a0`) is
  `v' = (1-friction)*tangent - bounce*normal`; the hero constructor (`0x4114f0`) sets both
  to zero, so Alex slides down a slope when standing still, as in the original.
- [The Windows comparison](tests/check_player.py) replays the original movement,
  narrow-phase contact, response and integration blocks for **140 ticks** on the
  starting floor. It compares horizontal/vertical position and velocity, reversal,
  a 193.497-unit single-jump rise, landing and release. This is not a recorded
  playthrough, nor proof of parity for every slope or corner.
  To inspect a custom route, `terrain trace DATA_DIR MAP_FILE` reads one
  `direction jump` pair per tick on stdin (`-1/0/1`, `0/1`). It prints
  `x y vx vy grounded action frame facing_left`; it does not change saves.
  `terrain play DATA_DIR MAP_FILE` runs the full Play tick instead: each stdin line
  is `TICKS DIRECTION JUMP`, `move TICKS X Y JUMP BOOST` (directions -1/0/1,
  positive Y is down, jump is an edge, boost is held), `at X Y` (move Alex there) or `shot OUT.png` (save the
  800 x 600 camera view, without the Java HUD), and it prints Alex's position,
  hearts, lives, money, treasure count/goal, secrets, air, exit state and
  outcome (0 playing, 1 complete, 2 game over, 3 challenge failed) after each line.
- [Swimming](terrain-core/movement.cpp): waterline quads mark the surface and
  type 1120 marks air springs. Environment 2 starts submerged; a lava
  border is not a swimmable surface.
  The low swim collision box and four swim clips come from `cat.ini`. The port
  estimates a 40-second air supply and 3x drain while boosting from the recorded
  gauge (4:42-4:56); steering, acceleration and the jump threshold are approximations.
- [Climbing](terrain-core/climbing.cpp): type 1109 pieces refer to their group
  by the leading one-based word. Properties 100 and 101 distinguish ladders and
  orientation. The drawn rope dips toward the supporting hand, leaving the
  physics probe and release timing unchanged. The visual grip follows the
  raised fist of the horizontal and sliding strips rather than the head.
  Sag, swing and slide motion are port approximations.
- [Platforms](terrain-core/platforms.cpp): moving platforms use their signed
  MAP travel and timing, and springboards use the placed impulse and thrust.
  Fragile and falling floors take their collision surfaces with them instead of
  leaving invisible ground. Motion curves and breaking after three impacts
  are approximations; the springs on 1-3 and lifts on 1-4 are visible in the recording.
  Type 1116 containers block walking, break on landing and scatter loose
  prizes. Type 1112 barrels roll along collision lines, carry passengers
  and stun ground enemies. Type 1110 presses slide behind the terrain and
  obstruct the passage while lowered. Rebound, loot distribution, rolling
  speeds and press damage are estimates informed by the supplied recording
  at 28:18, 34:56-35:27 and 46:17-46:24, not verified Windows formulas.
  Rotating barrels pair the type 209 rear with the colocated type 1102
  front (variant 14). The player turns with both pieces until the next
  jump, as in the recording around 3:31:50. The rotation rate comes from
  property 136; the launch trajectory is approximate.
- [Moving hazards](terrain-core/traps.cpp): type 1111 stones roll along WRF
  floors. Type 1113 covers falling cones, stalactites, icicles, timed drips
  and repeating obstacles. Landed cones can be kicked into ground enemies.
  The warning and recharge behavior uses MAP timing fields; contact bounds
  and trajectories are estimates based on the recording and local placements.
- [Collectibles](terrain-core/collectibles.cpp): the first `coins` layer contains 148 small
  coins, 29 big coins and three level stars. Type 1103's property 75 selects
  the bonus descriptor. Subtype 18 uses `[lucky_star]` (`0x41038B`); property
  157 identifies which star was taken, independently of pickup order. `bonus.ini`
  supplies the art, contact box, animation and scores (10/50 for coins, zero for a level star). Windows
  routines `0x45b570` and `0x410980` handle player-only activation, deactivation
  and award. Gems and treasure add money without changing the coin count.
  Life and heart pickups have their own effects. Rotating pickup glow effects and
  importing Windows profile saves are not implemented.
- [Android audio](android/src/main/java/org/alexgordon/terrain/PlayAudio.java):
  the world or bonus music loops from the selected tree. The simulation reports
  one-shot events for jumping, swimming, oxygen, damage, pickups, checkpoints,
  secrets, boxes, springboards and the exit. The Android worker combines the
  events across each batch of ticks; it does not play the same event once per
  redraw. Playback pauses on audio focus loss and while the game is paused.
  The sound choices and mix are not a comparison with the original audio.
- [Gameplay HUD](android/src/main/java/org/alexgordon/terrain/PlayHud.java):
  the money bag shows spendable points plus new earnings on this attempt,
  not the number of objects picked up. Small and big coins both increment the separate result tally by
  one. The star plate shows **one numeral**, not three empty slots. The two
  screen-space plates, grayscale masks and bitmap digits come from the user's
  game data. Layout and formatting follow the installed 800 x 600 Windows
  build (`game_menu.ini` sections `scores` / `star` and native draws `0x47A524`
  / `0x47AB93`). The bottom strip follows `[life]`, `[hit]` and `[level]`: the
  lives plate with `x3`, one heart per point of health (17 px apart, measured from
  footage) and the current level plate; **MENU** sits on `shop\menu_botton` as in
  `Resources.xml` `mnGame` and opens the pause panel. The phone scales the
  overlay uniformly inside the safe insets, centers the star, timer and oxygen
  displays and extends the bottom rope between the corner plates.
  **LEVEL COMPLETE!** and **GAME OVER!** are the game's own `level_up` /
  `game_over` strings in the `stage` font, centred with the baseline 4 px below
  the middle; the continue line uses the HUD font 26 px below the middle. The
  original says "click your left mouse button to continue"; the port asks for a tap.
  Touch controls and manual respawn remain port features.
- [Checkpoints](terrain-core/checkpoints.cpp): the three type-1104 actors on
  the `checkpoints` layer save their own MAP anchors: `(-1960,-560)`,
  `(831,-179)` and `(3409,-82)`. No button or landing is needed. Lucky changes
  from sleep to wake on first body contact, then cycles among six idle
  animations. Each Lucky can set the respawn point **once**; touching A, B,
  then A again leaves B active. The other eight layer entries are not checkpoints.
  The Windows contact handler (`0x459090`) sets the per-instance flag and saves
  the anchor before the wake animation finishes. The ordinary lost-life retry
  (`0x47d9a0` -> `0x412310`) restores it on the existing hero. Keeping coins,
  score and awake markers across a retry is consistent with that path; it was
  not verified by playing the Windows game. The port uses a per-tick box overlap
  and its own idle random sequence. **Respawn** is a port shortcut that costs no
  life. [PlaySave](android/src/main/java/org/alexgordon/terrain/PlaySave.java)
  saves the stage, awake markers, inventory, placed pickups, defeated enemies,
  discovered secrets, broken tiles and boxes, remaining power-up time,
  elapsed time and completion status.
  Barrels return to their starting positions on respawn.
  Loose drops and active animations are not saved.
- [Scenery](terrain-core/scenery.cpp): Play draws every sprite layer of the map
  in its original order, not just the two terrain layers: sky and underwater
  backdrop, distant treeline and sea, clouds, dunes, palms, signs, bushes and
  foreground palms. Lucky, Alex and the pickups are drawn between the layers
  before and after the `player` layer. Each layer's properties 49/50 are its
  horizontal and vertical scroll factors (sky 0.2, terrain 1, nearest palms
  1.6). The camera is centered:
  `screen = world - camera_center * factor + view_size / 2`. Evidence: the
  water, waterline and gradient strips are authored 800 px wide at `x=-401`
  with horizontal factor 0, so they cover the 800 px screen only if the camera is
  centered; an 800 x 600 render of the start also lines up with gameplay
  footage. Game.exe confirms both rules (`0x407a07`; layer factors `0x408910`);
  property 46 is not read at runtime. Rotated sprites turn **counter-clockwise**
  about their anchor for positive angles (`0x40782c`); the -45 degree arrow
  beside the first Lucky points down-right, as in the footage. Consecutive layers with the same factors are cached as
  one image; when the camera moves, the cache is shifted and only the newly exposed strip is drawn, and each
  cached row records its drawn span so compositing skips empty pixels.
  `terrain scene DATA_DIR MAP_FILE OUT.png center_x center_y [width height]`
  writes the same composite on Windows.
- [Camera](terrain-core/camera.cpp) follows the hero's body centre, `(x, y-65)`.
  It holds inside a 30 px horizontal / 80 px vertical dead zone, catches up by
  `(gap-30)^3/100^2` and `(gap-80)^3/80^2`, and jumps when the gap exceeds 130 /
  160 px (`0x437e60`). It is clamped to the MAP size centred on the origin
  (`0x438370`; 12800 x 3000 for level 1). The port steps it with each 10 ms
  tick, snaps it on Respawn, and omits the original 120 px movement lead.
- Scenery animation, all driven by the 10 ms tick: **bushes** (type 204,
  `0x432e40`) sway one edge with MAP 80/81 periods and 82/83 amplitudes, and spring
  away when Alex brushes through them (props 84-90); **clouds** (213) drift by
  MAP 124/100 units per tick and wrap around the level; the **sea**, **reflection**
  and **waterline** strips (201-203) are 5 x 5 or 5 x 2 meshes whose vertices bob
  +-8 px over 4 s, and the sea's texture follows the camera; **caustics** (1127)
  circle `fx\water_caustics2.tga` and blend it as 2 x source x destination.
  Waterfalls and lava streams (205) scroll a second texture inside the fixed
  mask. Light quads (definition property 5) add to the scene without painting
  opaque black rectangles. Type 210 pulses use the placed period and phase.
  The stream blend and glow curves are estimates.
  Random phases use the game's own LCG with a fixed seed, so they will not line
  up with a particular Windows run.
- [Enemies](terrain-core/enemies.cpp): read the local descriptor for each enemy
  kind present. Walking enemies share patrol, contact and drop handling; fish,
  sharks, birds and mines follow the placed paths. Quiet walking keeps sleeping
  dogs asleep. Crossing actors (1122) use separate bird and fish descriptors;
  a carrying bird releases its load above the player. Specialized attacks and
  exact path timing are incomplete. For turtles (1107, `cWarrior` kind 7, `turtle.ini`):
  each idles 2 s (MAP 140) with a random idle clip, then walks at up to 0.7 units/tick
  to the far end of its MAP 54 range, turning early at walls and ledges. The art
  faces left and is mirrored when walking right. Landing with the feet above 80%
  of the turtle's height stuns it (it drops out of the level) and bounces Alex
  (3 units plus a thrust over 24 ticks; the thrust curve is a port inference) and
  scatters 5-11 coins (`[drop_item]`). Dropped coins add money but not the
  `n/177` tally; their arc and a 0.25 s pickup delay are fitted to footage 3:34,
  and the burst can include a life or heart. Any other overlap costs one heart and
  knocks Alex 8 units away and down (`0x440bf0`, `0x41d250`).
- [Hearts and lives](terrain-core/game.cpp): a hit starts 100 ticks of blinking
  invulnerability (hidden 6 ticks, shown 5) and the `[damage]` pose. At zero hearts
  Alex plays `[die]`, loses a life and restarts at the last Lucky with four hearts
  (the 0.5 s pause before the restart is a port choice); losing the third life
  shows **GAME OVER!**. Whether stomped turtles return after a lost life is unknown;
  the port leaves them stunned. The original also sets the hero's bounce to 1.0 when
  he is hit (`0x41d858`), so a knockback rebounds off walls; where that is reset has
  not been traced, and the port keeps the bounce at zero.
- [Level exit](terrain-core/exit.cpp) (`cEntrance` 1105 and `cEntranceFlag` 1106,
  `entrance.ini`): until it is reached, the door's pupils lean up to 8 px toward
  Alex's head under the eyelid plate (`0x4613f0`). Contact locks input; the flag
  grows and climbs the pole over 1 s while waving (16 frames per 700 ms), and orange
  sparkles start over the crystal. Then the rock dissolves: the door art is a 32 x 32
  grid on a jittered mesh (`0x460970`, `0x470410`); its 785 solid cells are released
  top-down in random columns, five per tick, each fading over 250 ms and sending out
  a rock chip, dust, a spark and an additive blue light ray (`0x460b70`, the
  engine's three-keyframe particle types from `0x42ca60`). Sand dust rises from
  the base, and the camera shakes for 2 s by at most 1.7 px, added after the map
  clamp. The crystal gate appears 182 ticks later, pulsing, with a light sheen
  (`blink.tga`) sweeping down it every 2.5-6.5 s. Alex waits on the ground, waves
  (`[win]`), and after 150 ticks the banner appears; the footage shows him fading
  out during those 150 ticks, so the port fades him too. The original's contact
  box is not traced: in footage 5:10 the flag starts once Alex reaches the
  door's centre line, so the port triggers there rather than at the rock's edge.
  The world-1 dust tint and the particles' place in the draw order are inferred.
  The [results panel](android/src/main/java/org/alexgordon/terrain/ResultScreen.java)
  uses `dlgLevelUp` or `dlgBonusComplete` from the selected tree. The world
  route reads type 211 nodes sorted by world and stage: properties 160/161
  are zero-based indices, 162 is the star price, 163 the loading hint and
  164 the bonus flag. A partial folder without the world map uses the
  next consecutive stage in the same area if present.
- The penguin guide (type 207) displays hints from `Resources.xml`, with
  mobile wording for swimming, ropes and double jumps. The game tracks
  secret zones (212) with a brief message on first discovery, fall zones
  (1126), contact hazards (206), ice, lava and
  temporary power-ups. Timings and contact rules are approximations.
- On the tested installation 5-8 refers to a missing `design6/decor/cactus_4`.
  Android logs and skips absent static foreground decorations only. A missing
  sprite also used by terrain, actors or another layer is still a load error.
- This is not a verified one-to-one port. Story motion curves, reading times,
  some unlock and reward rules, map transitions, enemy attacks, audio and
  effects are approximations. Player name entry, level selection and folder
  selection use Android controls. A successful route is not proof of matching
  difficulty, all pickups or every interaction.

To repeat the integration check, set `JAVA_HOME` to your JDK and install
`Pillow` and `unicorn` into a local Python environment (test-only).
With the build-local packages already installed on this PC:

```powershell
$env:PYTHONPATH = (Resolve-Path .\build\reference-deps).Path
py .\tests\check_terrain.py 'C:\Program Files (x86)\ToomkyGames.com\Alex Gordon' .\build\terrain
py .\tests\check_player.py 'C:\Program Files (x86)\ToomkyGames.com\Alex Gordon' .\build\terrain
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
| Header | 8-byte magic `MAP_V3.0`, 1-byte revision, 64 bytes of metadata (environment at byte 9, collection flag at 10, 16-bit seconds at 11) |
| Body header | 128-byte field, then two 32-bit map dimensions |
| Definitions | 16-bit count, followed by that many blocks |
| Instances | Two 16-bit counts, followed by their combined number of blocks. Each block's tag indexes the definitions, starting at zero. |
| Layers | 16-bit count, followed by one **pair** of blocks per layer |

Every block starts with its total 32-bit byte length (including the header)
and a 16-bit tag. The rest is type-specific. Block boundaries, instance
references, and end-of-file alignment were checked on all 51 pairs; only some
payload meanings and gameplay behaviors are known. The two dimensions
agree with the span of the first four WRF segments on all 50 numbered maps.
The world map reports width `3899`, versus a segment span of `3898`.

WRF starts with a 1-byte revision and 32-bit segment count. Each on-disk
segment is **21 bytes**: `x1, y1, x2, y2, length` as five IEEE-754 binary32
values, then a one-byte tag. The Windows reader expands this to 24 bytes in
memory. The interpretation of the coordinates and length is corroborated by
the endpoints of all 8,534 segments. The port treats bit 0 as solid and
uses bit 3 to associate movable or breakable surfaces with their tiles.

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
definitions, 3,524 instances, 39 layers, and 124 segments.

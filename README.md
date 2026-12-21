# Alex Gordon for Android

A community port of the Windows platformer *Alex Gordon*. Play in full screen
with touch controls or a gamepad, follow the story across five worlds, and
spend your treasure on island upgrades.

Automated replays cleared **all 50 levels** (35 campaign, 15 bonus) using
only player inputs. Some enemy behavior and story timing still differ from Windows.

## Phone gameplay

[Watch the full level 1-4 run on Android: Garden of Eden (MP4, 1:45)](demo_media/gameplay.mp4)

![Alex at sunset in level 1-2 with the touch controls visible](demo_media/sunset.jpg)

| Level 1-2: Rope crossings | Level 1-2: Crystal gate | Level 1-3: After dark |
| :---: | :---: | :---: |
| ![Alex hanging from a rope above three turtles](demo_media/rope-crossing.jpg) | ![The stone doorway breaking apart to reveal the crystal gate](demo_media/crystal-gate.jpg) | ![Alex swimming beneath a wooden pier with the oxygen gauge visible](demo_media/swimming.jpg) |
| ![Alex climbing toward a trail of coins](demo_media/coin-trail.jpg) | ![Level complete banner over the open gate](demo_media/level-complete.jpg) | ![Alex on the pier beside a thatched hut at night](demo_media/night-pier.jpg) |

## Play on Android

You'll need Android 8.0+ on an ARM64 phone or x86-64 emulator.
The original game files aren't included in this repository.

1. **Get the Windows game.** Use your own legal copy, or select **Download for PC** on [Alex Gordon at ToomkyGames](https://toomkygames.com/download-free-games/alex-gordon/) and install it on Windows.
2. **Find the game files.** Right-click the game's desktop shortcut and choose **Open file location**. Look for the `data` folder next to `Game.exe`, for example:
   `C:\Program Files (x86)\ToomkyGames.com\Alex Gordon\data`
3. **Copy the whole folder** to `Documents\AlexGordon\data` on your phone. Keep `Resources.xml` and all subfolders, including `maps`, `images` and `objects`, together.
4. **Start the port.** Open [android/](android/) in [Android Studio](https://developer.android.com/studio) and run it on your device. Tap **Choose data folder**, select `data` itself (not `maps`), then tap **Play**.

**Single APK:** For content you have permission to bundle, put your compatible
pack in `android/src/main/assets/data/` before building. A fresh install reads
it directly from the APK. Existing installs keep their selected folder and saves.

Drag the left pad to move. Tap **Jump** or hold **Boost** on the right.
On a gamepad, use the left stick to move, **A** to jump and **X** to boost.

## Code and tools

| Area | Tools and technology |
| --- | --- |
| [Shared engine](terrain-core/) | C++17 and CMake for gameplay and rendering on Android and in the [Windows tools](windows-terrain-tool/) |
| [Android app](android/) | Java, Gradle, Android NDK and [JNI](android/src/main/cpp/terrain_jni.cpp) |
| Research | [REA](https://rea.tools/) and [Ghidra](https://github.com/NationalSecurityAgency/ghidra) for analysis, plus a [Java reader](java-reference-reader/) for MAP and WRF files |
| [Tests](tests/) | CTest, Python, [Robolectric](tests/android-host/) and [Android device tests](android/src/androidTest/) |

# Alex Gordon for Android

A community port of the Windows platformer *Alex Gordon*. Play in full screen
with touch controls or a gamepad, follow the story across five worlds, and
spend your treasure on island upgrades.

Automated replays cleared **all 50 levels** (35 campaign, 15 bonus) using
only player inputs. Some enemy behavior and story timing still differ from Windows.

## Play on Android

You'll need Android 8.0+ on an ARM64 phone or x86-64 emulator.
This repository doesn't include the original game assets.

1. Open [android/](android/) in [Android Studio](https://developer.android.com/studio) and run the app.
2. If prompted, copy your Windows game's `data` folder to `Documents\AlexGordon\data` on the device.
3. Tap **Choose data folder**, select `data` itself, then tap **Play**.

**Single APK:** For content you have permission to bundle, put your compatible
pack in `android/src/main/assets/data/` before building. A fresh install reads
it directly from the APK. Existing installs keep their selected folder and saves.

Drag the left pad to move. Tap **Jump** or hold **Boost** on the right.
On a gamepad, use the left stick to move, **A** to jump and **X** to boost.

## Phone gameplay

*Coming soon: screenshots and a gameplay video recorded on an Android phone.*

<!-- Screenshots: insert the phone images here. -->
<!-- Gameplay video: paste the video link on its own line here. -->

## Code and tools

| Area | Tools and technology |
| --- | --- |
| [Shared engine](terrain-core/) | C++17 and CMake for gameplay and rendering on Android and in the [Windows tools](windows-terrain-tool/) |
| [Android app](android/) | Java, Gradle, Android NDK and [JNI](android/src/main/cpp/terrain_jni.cpp) |
| Research | [REA](https://rea.tools/) and [Ghidra](https://github.com/NationalSecurityAgency/ghidra) for analysis, plus a [Java reader](java-reference-reader/) for MAP and WRF files |
| [Tests](tests/) | CTest, Python, [Robolectric](tests/android-host/) and [Android device tests](android/src/androidTest/) |

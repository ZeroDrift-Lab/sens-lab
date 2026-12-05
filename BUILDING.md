# Sens Lab

A native C++ aim trainer that finds your best **Valorant** or **CS2** sensitivity. It runs two
blind tests at hidden sensitivities around your current one, then a model fits a
performance curve for each test and combines them into one recommendation, with a
confidence range.

- **Flick test:** single red orbs at random angles (10–44° away). Measures speed
  (Fitts throughput), accuracy, reaction time, and where your first flick stops
  (short, on target, or past it).
- **Tracking test:** an enemy strafes on a catwalk at slow (3 m/s), medium (6 m/s)
  and fast (9.5 m/s) speeds with random direction changes. Measures time on body
  and head, closeness to the chest, lag behind the strafe, time lost after each
  direction change, and aim jitter.
- **Combined pick:** each test's curve is weighted by your chosen priority
  (60/40 flick/tracking by default) and by how reliable that test's data
  was. A bootstrap resample gives the 80% range.

## Game modes

Pick **Valorant** or **CS2** at the top of the menu. Each mode copies that game's
rules, so the number it gives you goes straight into the game:

| | Valorant | CS2 |
|---|---|---|
| Turn per mouse count at sens 1.0 | 0.07° | 0.022° (`m_yaw`) |
| Field of view | 103° wide at 16:9 | 90° at 4:3, which is 106° wide at 16:9 |
| Tracking speeds (slow / medium / fast) | 3.0 / 6.0 / 9.5 m/s | 3.3 / 5.7 / 6.35 m/s (shift-walk, rifle run, knife) |
| Strafe style | near-instant direction changes | slower acceleration, quick counter-strafe ADAD at fast speed |

Both modes widen the view on wider screens while keeping the vertical view fixed,
as the games do. Each game keeps its own saved sens, and results show the
equivalent in the other game (CS2 sens = Valorant sens × 3.18).

## Get it on Windows

**Option 1: one-click setup on your PC.** Unzip the folder and double-click
**`Setup.bat`**. It installs anything missing (Git, CMake and the Visual Studio 2022
C++ Build Tools, using winget), builds Sens Lab, installs it to
`%LOCALAPPDATA%\Programs\Sens Lab`, adds Start menu and desktop shortcuts, and
launches it. If the build tools aren't installed yet, expect a 2–3 GB download and
10–20 minutes the first time. If [Inno Setup 6](https://jrsoftware.org/isdl.php) is
installed, it also writes `dist\SensLab-Setup.exe`, an installer you can pass to friends.

**Option 2: let GitHub build the .exe and installer.** Put this folder in a GitHub
repository and push it. The included workflow (`.github/workflows/build-windows.yml`)
builds on GitHub's Windows machines in about 5 minutes. Open the run on the
**Actions** tab and download **SensLab-Windows** from *Artifacts*. It contains:
- `SensLab-Setup.exe`: the installer (no admin rights needed, with an uninstaller).
- `senslab.exe`: the portable version; it runs on its own.

Push a tag such as `v1.0.0` and the workflow also publishes both on the repo's
**Releases** page as a permanent download link.

The exe isn't code-signed, so Windows SmartScreen may say "Windows protected your
PC" the first time. Click **More info → Run anyway**.

## Build and run

You need **CMake 3.16+**, a **C++17 compiler** and **git**. The first build downloads
and compiles [raylib 5.5](https://github.com/raysan5/raylib) automatically, which
takes a minute or two.

**Windows (Visual Studio 2022)**
1. Install Visual Studio 2022 with *Desktop development with C++*, plus CMake and git.
2. Double-click `build.bat`, or run:
   ```
   cmake -S . -B build
   cmake --build build --config Release
   build\Release\senslab.exe
   ```

**Windows (MSYS2 / MinGW)**
```
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
build\senslab.exe
```

**Linux**
Install the X11/OpenGL headers first, for example on Ubuntu:
`sudo apt install build-essential cmake git libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev`.
Then run `./build.sh`.

**macOS**
`xcode-select --install`, `brew install cmake`, then `./build.sh`.

## Using it

1. Choose **Valorant** or **CS2**, then enter your sens for that game and your **mouse DPI**.
2. Pick **Full test** (flick and tracking), or one test only. The length is set in
   Settings (Quick about 2.5 min, Standard about 5 min, Precise about 7 min).
3. Every round after the warm-up uses a hidden sens between 0.6× and 1.67× yours.
   Standard and Precise then add 3 refine rounds close to your best value. Keep
   your grip, posture and mousepad position the same throughout.
4. Read the results:
   - **Overview:** the pick, its range, eDPI, cm/360 and the other game's equivalent, plus the
     model's findings in plain language.
   - **Flick** and **Tracking:** charts and per-round tables. The Tracking tab also
     shows the best sens at each strafe speed.
5. **Practice flicks** and **Practice tracking** run 60-second drills at the new
   sens. **Retest around it** runs a fresh test centred on the new value.

Esc pauses (an interrupted target or tracking segment is thrown away, so the pause
doesn't count). F11 toggles borderless fullscreen.

### Settings
Test length; flick/tracking weighting; crosshair colour and size; sound; graphics
(Low, Medium adds bloom, High and Ultra also render at 1.5× or 2× resolution for
clean edges); FPS cap; FPS counter.

### Files it writes
In `%APPDATA%\SensLab` on Windows (`~/Library/Application Support/SensLab` on macOS,
`~/.local/share/senslab` on Linux):
- `senslab.cfg`: your settings.
- `senslab_history.csv`: one line per completed test.
- `senslab_report_<date>.txt`: written when you click **Save report**.

## Notes on accuracy

- Mouse input is **raw**: it bypasses Windows pointer speed and "Enhance pointer
  precision", the same as Valorant and CS2.
- One test is a snapshot. Fatigue and warm-up both matter, so if the confidence is
  under about 60%, run **Precise** or **Retest around it** on another day before
  committing to a big change.
- A change of more than about 20% can feel wrong for a few sessions even when it's
  right. Practise at the new value before you judge it.

## Project layout

```
src/main.cpp      game: arena, rendering, both tests, UI, results
src/model.hpp     scoring, curve fitting, fusion, bootstrap, insights (no graphics)
src/shaders.hpp   GLSL 330 shaders: lighting, neon grid, fresnel orbs, fog, bloom, post
tests/            model tests with simulated players, and a headless self-test driver
res/              app icon
installer/        Inno Setup script for SensLab-Setup.exe
.github/          GitHub Actions workflow that builds the exe and installer
Setup.bat         one-click build + install on Windows (runs setup.ps1)
```

Run the model tests with `cmake -S . -B build -DSENSLAB_TESTS=ON && cmake --build build && ctest --test-dir build`.

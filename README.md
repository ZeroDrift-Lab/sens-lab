<p align="center"><img src="brand/zerodrift-logo-horizontal-dark.png" alt="Zero Drift" width="520"></p>

# Sens Lab

**Find the sens you aim best with.** Sens Lab runs blind flick and tracking tests at hidden
sensitivities, then a model picks the Valorant or CS2 sensitivity your aim actually peaks at.

**[Download for Windows](https://github.com/ZeroDrift-Lab/sens-lab/releases/latest/download/SensLab-Setup.exe)** ·
[Website](https://zerodrift-lab.github.io/sens-lab/) ·
[Discord](https://discord.gg/Rb8x6sMa8k) ·
[All releases](https://github.com/ZeroDrift-Lab/sens-lab/releases)

## What it does
- **Blind flick test:** single targets at random angles. Measures speed (Fitts throughput), accuracy, reaction time and where your first flick stops.
- **Tracking test:** an enemy strafes at slow, medium and fast speeds. Measures time on target, lag behind the strafe and recovery after direction changes.
- **The model:** fits a performance curve for each test, weighs them (60/40 flick to tracking by default), and gives one sens with an 80% range.
- **Valorant and CS2 modes** with each game's sens scale, field of view and movement speeds.

## Repository layout
| Folder | What's in it |
| --- | --- |
| `src/`, `tests/`, `CMakeLists.txt` | Sens Lab, in C++17 with raylib 5.5 |
| `installer/`, `.github/workflows/` | The Windows installer script and the automatic build |
| `docs/` | The website, served by GitHub Pages |
| `community/discord-bot/` | The Zero Drift Discord bot (Python, discord.py) |
| `community/server-builder/` | The script that builds the Discord server layout |
| `brand/` | Logos, icons and banners |

## Build it yourself
See [BUILDING.md](BUILDING.md). On Windows, double-click `Setup.bat`.

## Releases
Every push builds `senslab.exe` and `SensLab-Setup.exe` on GitHub Actions. Pushing a tag
like `v1.0.0` publishes them on the Releases page, which the website's download button uses.

Sens Lab is not affiliated with Riot Games or Valve.

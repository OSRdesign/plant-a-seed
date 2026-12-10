![Plant a seed](docs/hero.png)

A tiny USB dongle that keeps you company while you work with [Claude Code](https://claude.com/claude-code),
and holds a tree that grows with the days you spend there. [Where it comes from](SEED.md).

<p align="center"><img src="docs/wish.gif" alt="The gardener plants a seed and stays through the seasons"></p>

## What it does

![Companion screens](docs/companion.png)

- **Companion.** An animated critter shows what Claude Code is doing: thinking, coding, searching, running, done.
- **Approve with the button** (optional). Permission requests appear on the screen.
- **PC monitor.** Free memory and disk space, CPU, NVIDIA GPU, network.
- **Screensaver.** Five little scenes.

![Scenes](docs/scenes.gif)

- **Garden.** Plant one seed. Come back.

![Garden](docs/garden.png)

*The pictures of the device are drawn renders; what's on its screen is the project's own output.*

## What you need

- An ESP32-S3 dongle with a 0.96" 160x80 ST7735 screen, a microSD slot, 16 MB flash and 8 MB PSRAM.
  Built and tested on the board documented at [ronenkr/Pocket-Dongle-S3](https://github.com/ronenkr/Pocket-Dongle-S3).
  Similar-looking dongles often use different pins: check yours first.
- A microSD card formatted FAT32 (1 GB is plenty).
- Python 3.8+ and Claude Code. Tested on Windows 11. macOS and Linux have not been tried.

## Plant it

Download this repository (**Code > Download ZIP**), unzip it somewhere permanent (Claude Code will point to it),
open a terminal in that folder, then:

    python plant.py

It asks before each change:

| Step | What happens | By hand |
|---|---|---|
| Packages | installs pyserial, psutil, pillow, esptool | `pip install -r requirements.txt` |
| Flash | writes `release/*.bin`; hold the button while plugging in. **Replaces the dongle's firmware** | `esptool.py write_flash`, offsets in `plant.py` |
| Draw | renders the animations from code | `python sprites/make_sprites.py`, `python sprites/make_savers.py` |
| Copy | sends them to the SD card over USB | `python host/upload_sprites.py` |
| Pack | puts this project on the card, in `/kit` | `python host/pack_card.py` |
| Connect | adds hooks to your Claude Code settings (a `.bak` copy is kept) | `python host/install.py --global --no-button` |

Then send Claude Code a prompt, tap the button four times, and **hold it to plant**.

`python plant.py --no-flash` updates a dongle that already runs this firmware.

## The button

| When | Press | Effect |
|---|---|---|
| Permission question | hold 1.2 s | allow |
| Permission question | double tap | deny |
| Permission question | single tap, or nothing for 20 s | answer on the computer |
| Empty garden | hold 1.5 s | plant |
| Otherwise | tap | next page: Claude, monitor, stats, screensaver, garden |
| Otherwise | hold 1.5 s | flip the screen |

## Before you let the button approve things

It is off unless you say yes in `plant.py` (or run `install.py` without `--no-button`).

- Read the screen before holding. For file edits it shows the file's path, **not the change**.
- Long or tall requests, and ones with characters it can't show, can only be answered on the computer.
- While a question is on the dongle, the computer's own prompt may wait up to 20 seconds. Tap once to hand it over.

## How it works

    Claude Code --hooks--> host/bridge.py (127.0.0.1 only) --USB serial--> dongle (+ SD card)

`hook.py` starts the bridge when a session starts. The bridge only talks to your own computer and the dongle.
It holds the serial port, so stop it before flashing:

    curl -X POST -H "Content-Type: application/json" -d "{}" http://127.0.0.1:47653/quit

`python host/demo.py` shows every state. Uninstall with `python host/install.py --global --remove`.

## Change it, or plant it elsewhere

- Animations and scenes are plain drawing code in `sprites/`.
- Firmware: `cd firmware`, then `pio run -t upload` ([PlatformIO](https://platformio.org)).
- Another board: the screen pins and offsets are at the top of `firmware/src/main.cpp`, the SD pins in
  `mountSd()`, the button in `BUTTON`. Layouts assume 160x80. Ports to other hardware are welcome:
  every one is another place for a seed.

## Credits

Hardware documentation: [ronenkr/Pocket-Dongle-S3](https://github.com/ronenkr/Pocket-Dongle-S3).
Graphics library: [LovyanGFX](https://github.com/lovyan03/LovyanGFX). Built on
[Arduino-ESP32](https://github.com/espressif/arduino-esp32). Made with Claude.

This is a personal project, not made or endorsed by Anthropic.

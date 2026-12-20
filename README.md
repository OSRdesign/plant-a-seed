![Plant a seed](docs/hero.png)

[![Latest release](https://img.shields.io/github/v/release/OSRdesign/plant-a-seed?color=d97757)](https://github.com/OSRdesign/plant-a-seed/releases/latest)
[![Stars](https://img.shields.io/github/stars/OSRdesign/plant-a-seed?color=d97757)](https://github.com/OSRdesign/plant-a-seed/stargazers)
[![For Claude Code](https://img.shields.io/badge/for-Claude%20Code-d97757)](https://claude.com/claude-code)
[![Boards](https://img.shields.io/badge/boards-10-3fa650)](#set-it-up-with-claude)
[![ESP32](https://img.shields.io/badge/ESP32-%7C%20S3%20%7C%20C6%20%2B%20RP2040-555555)](https://www.espressif.com/en/products/socs)
[![PlatformIO](https://img.shields.io/badge/built%20with-PlatformIO-f5822a)](https://platformio.org)
[![License](https://img.shields.io/badge/license-MIT%20%2B%20Commons%20Clause-blue)](LICENSE)

A tiny USB dongle that keeps you company while you work with [Claude Code](https://claude.com/claude-code),
and holds a tree that grows with the days you spend there. [Where it comes from](SEED.md).

It also runs on the **[CYD touch screen](#on-a-cyd-esp32-2432s028)**, the **[Waveshare 2.8" touch board](#on-a-waveshare-esp32-s3-touch-lcd-28)**,
the **[round Waveshare 1.28" touch board](#on-a-waveshare-esp32-s3-touch-lcd-128-round)**,
the **[round Waveshare RP2040 1.28" board](#on-a-waveshare-rp2040-touch-lcd-128-round)** (cable only),
the **[Guition 3.5" touch board](#on-a-guition-jc3248w535)**,
the **[Waveshare ESP32-C6 1.47" board](#on-a-waveshare-esp32-c6-lcd-147)**,
the **[M5StickC Plus 1.1](#on-an-m5stickc-plus-11)**, the **[M5Stack AtomS3](#on-an-m5stack-atoms3)** and the **[LilyGO T-Display S3](#on-a-lilygo-t-display-s3)**, with or without a cable. The dongle has two firmwares:
the first one (`firmware/`) and a newer one built on LVGL, with Bluetooth ([see below](#dongle-with-lvgl-and-bluetooth)).

<p align="center"><img src="docs/wish.gif" alt="The gardener plants a seed and stays through the seasons"></p>

![The round boards: who is working, who needs you, what is left](docs/round.png)

## Set it up with Claude

**No tools at hand?** [Flash your board from the browser](https://osrdesign.github.io/plant-a-seed/flash/) (Chrome or Edge), then
connect it to Claude Code as below.

Plug in the board, open [Claude Code](https://claude.com/claude-code) in the folder where you want the project to
live, and paste:

    Download https://github.com/OSRdesign/plant-a-seed into this folder, then follow its .claude/skills/plant-setup/SKILL.md to set it up with me.

Claude installs what is missing, backs up your board, flashes it, connects Claude Code, tests it with you and,
on a CYD, sets up Bluetooth. It asks before each change. Already downloaded it? Open Claude Code in the project
folder and type `/plant-setup`. The same steps by hand are described below.

## What it does

![Companion screens](docs/companion.png)

- **Companion.** An animated critter shows what Claude Code is doing: thinking, coding, searching, running, done.
- **Approve with the button** (optional, on a touch board or the first dongle firmware). Permission requests appear on the screen. The LVGL dongle only shows them and draws your attention; you answer on the computer.
- **PC monitor.** Free memory, free disk space, CPU and GPU load, in four big tiles.
- **Screensaver.** Five little scenes.

![Scenes](docs/scenes.gif)

- **Garden.** Plant one seed. Come back.

![Garden](docs/garden.png)

*The pictures of the device are drawn renders; what's on its screen is the project's own output.*

## On a CYD (ESP32-2432S028)

The "Cheap Yellow Display" has a 2.8" 320x240 touch screen, an RGB LED and Bluetooth, so it gets its own,
larger interface. **Both versions work with the same firmware:** one micro-USB port (ILI9341 screen) and two
USB ports (ST7789 screen) have been tested; the screen is detected at start-up.

![CYD screens](docs/cyd.png)

![CYD scenes and garden](docs/cyd-scenes.png)

*Screenshots from the board, with made-up data.*

Everything the dongle does, plus:

- **Touch.** Tap a tab or swipe. **Hold to allow**, tap to deny, or hand the question back to the computer.
- **Sessions and subagents** listed side by side when several things are running.
- **Plan usage** (Claude Pro or Max): session and week, with reset times. Scroll for model, context, cost and lines.
- **Five scenes drawn live,** and the same garden in a bigger sky. Under **More → Screensaver**, tap through them
  and **Select**, or leave them taking turns.
- **A zen garden,** the last picture there. The mascot carries in one to nine rocks, slowly rakes shapes around
  them, salutes, and begins another. It only moves while on screen, and carries on where it stopped, even after
  unplugging.
- **A light on the back** for questions, results and warnings, with a preview of every signal under More.
  It nags if Claude has waited two minutes for you.
- **Brightness** setting, dimmed from 22:00 to 07:00. The BOOT button turns the picture upside down, and so does the **Flip Screen** switch at the bottom of More (for a board in a case).
- **A brake.** While Claude works, hold **Hold to stop**: it is stopped at its next step, and the command it was
  about to run is refused. A command already running finishes first. It stops every session that is working.
- **A forecast.** If at the present pace you would reach the 5-hour limit before it resets, Stats says when, and
  the light warns you half an hour ahead. (Needs the status line, see the setup.)
- **Your day as a ribbon.** Under the tiles in Stats, today from midnight to midnight: orange while Claude worked,
  yellow while it was your turn (a question, or a finished task you had not answered, for up to ten minutes).
- **A time-lapse of your garden.** From its second day, tap the **Day** label: a few seconds from seed to today,
  through the seasons it has seen. Tap again to stop.
- **While you were away.** After a quarter of an hour without keyboard or mouse, your first touch shows what
  happened: tasks finished, who needs you, how far the session limit moved. (Outside Windows: without a prompt.)
- **A jar of notes.** If you allow it, Claude can leave you a short note now and then. A jar appears in the garden:
  tap it to read. The note also shows in your terminal, as a last line starting `Jar note:`, and the notes stay on
  your computer. Turn it on in the guided setup (or `python host/install.py --global --notes`; `--no-notes` to stop).
- **Bluetooth,** so the board only needs power.

### Set it up

With the board plugged in, from this folder (an SD card is optional: it keeps a second copy of the garden):

    pip install -r requirements.txt platformio
    pio run -d firmware-cyd -e cyd -t upload
    python host/install.py --global --statusline --no-button

**This replaces the board's firmware.** To be able to go back, save it first:
`esptool.py --port PORT read_flash 0 0x400000 original.bin`.

Leave out `--no-button` to let the screen allow or deny permission requests: read
[this first](#before-you-let-the-button-approve-things). `--statusline` sends your usage figures to the screen,
through Claude Code's status line; if you already have one, it is left alone. Then send Claude Code a prompt,
open **Garden** and hold to plant.

### Without the cable (optional)

1. Power the board from a charger: while it is on the computer's USB, the bridge uses the cable.
2. On the board: **More > Bluetooth > Start Pairing**.
3. On the computer: Bluetooth settings, add **Plant-a-seed XXXX** (its name is at the top of that page on the
   board), and type the six digits the board shows.
4. On Windows the bridge does the rest: it sees the new pairing and fetches the board's key by Bluetooth, within
   10 minutes. On macOS or Linux run `python host/setup.py ble-enroll`. A cable takes over whenever it is plugged in.

**Several boards:** do the same with each. The computer keeps one key per board and uses whichever is powered
(the one used last, if several are).

The link is encrypted, and a code is only shown while you have pairing open. On top of that, step 1 gives the
board a secret key: the computer sends nothing to a device that cannot prove it has it, and ignores unsigned
permission answers. The key is also in `host/ble.json`: keep that file to yourself.

## What you need (dongle)
- An ESP32-S3 dongle with a 0.96" 160x80 ST7735 screen, a microSD slot, 16 MB flash and 8 MB PSRAM.
  Built and tested on the board documented at [ronenkr/Pocket-Dongle-S3](https://github.com/ronenkr/Pocket-Dongle-S3).
  Similar-looking dongles often use different pins: check yours first.
- A microSD card formatted FAT32 (1 GB is plenty).
- Python 3.8+ and Claude Code. Tested on Windows 11. macOS and Linux have not been tried.

## Plant it (dongle)

Download this repository (**Code > Download ZIP**), unzip it somewhere permanent (Claude Code will point to it),
open a terminal in that folder, then:

    python plant.py

It asks before each change:

| Step | What happens | By hand |
|---|---|---|
| Packages | installs pyserial, psutil, pillow, esptool | `pip install -r requirements.txt` |
| Flash | writes `release/dongle-lvgl/*.bin` (`--classic`: `release/*.bin`, the first firmware); hold the button while plugging in. **Replaces the dongle's firmware** | `esptool.py write_flash`, offsets in `plant.py` |
| Draw | renders the animations from code | `python sprites/make_sprites.py`, `python sprites/make_savers.py` |
| Copy | sends them to the SD card over USB | `python host/upload_sprites.py` |
| Pack | puts this project on the card, in `/kit` | `python host/pack_card.py` |
| Connect | adds hooks to your Claude Code settings (a `.bak` copy is kept) | `python host/install.py --global --no-button` |

Then send Claude Code a prompt, tap the button four times, and **hold it to plant**.

`python plant.py --no-flash` updates a dongle that already runs this firmware.

## Plant it (CYD)

Same command, then answer `cyd` (or `python plant.py --board cyd`). Plug the board in over USB (no button needed).
It offers a full flash backup, writes `release/cyd/*.bin` (**replaces the board's firmware**), and connects
Claude Code with the status line. For Bluetooth, follow
[Without the cable](#without-the-cable-optional). To rebuild the binaries: `pio run -d firmware-cyd -e cyd`, then copy
`bootloader.bin`, `partitions.bin` and `firmware.bin` from `firmware-cyd/.pio/build/cyd/` to `release/cyd/`.

## Dongle with LVGL and Bluetooth

`firmware-lvgl/` rebuilds the dongle's screens on [LVGL](https://lvgl.io), the toolkit the CYD uses, and adds
Bluetooth. It reads the same SD card, keeps the same tree and speaks the same protocol, so the computer side is the same.

- **Claude:** the critter on a breathing glow in the state colour, the title, scrolling detail, timer, session dots.
- **Monitor:** four big numbers in four tiles: free RAM, free disk, CPU load, GPU load (no graph, no network). A tall bar on the left of each tile fills as it gets worse; the number turns yellow then red (free below 25 % / 10 %, load from 70 % / 90 %).
- **Stats:** only the two plan limits, 5 hours and 7 days, as big percentages with a bar (yellow from 75 %, red from 90 %), when the 5-hour window resets and when the week will be full.
- **Screensaver:** the five scenes, drawn live on the chip (no SD card needed), or the zen garden (the mascot rakes the sand around its rocks).
- **Garden:** the same tree, redrawn with round leaves, soft hills, a drifting cloud and the seasons.
- **Bluetooth:** the name of the board and whether a computer is connected.
- **Attention:** when Claude needs you, a card takes over the screen with a flashing bar and what is being asked
  ("? Bash", the command). A "while you were away" summary follows a break.

**Four ways up.** Depending on which USB port the dongle sits in, the screen may be easier to read upright: every page has a portrait layout (80x160) as well as the landscape one, and the screensaver scenes, the zen garden and the garden show a window of their picture with extra sky and ground.

**A display, not a controller.** One button on the back is fine for a passing tap, not for approving things or for
setup, so the LVGL dongle never answers Claude: it shows progress and stats, and draws attention only when you are
needed. You answer on the computer (or on a CYD). Setup is done from the computer too. The notes jar, the brake and
night dimming are left out on purpose.

| Press | Effect |
|---|---|
| tap | next page: Claude, monitor, stats, screensaver, garden, Bluetooth (the first tap after a break shows the summary; on a card or the screensaver it only dismisses it) |
| hold 1.5 s | plant the first seed (empty garden page); anywhere else turn the screen to the next of the four ways up (landscape, portrait, landscape upside down, portrait upside down). The board restarts to lay the pages out again, which takes about two seconds |

From the computer, with the dongle on USB:

| Command | Effect |
|---|---|
| `python host/setup.py ble-pair` | give the dongle a wireless key and open pairing for two minutes (it shows a six-digit code) |
| `python host/setup.py ble-reset` | the dongle forgets its paired computers and the key; so does this computer |
| `python host/setup.py saver all\|1..5\|zen` | what the screensaver keeps |

**Set it up.** `python plant.py` does all of it: it flashes `release/dongle-lvgl` (hold the button while plugging in),
copies the content, connects Claude Code (answering "show what Claude asks" adds the card) and then offers Bluetooth
pairing. By hand:

    python host/setup.py backup --port COMx
    python host/setup.py flash --board dongle-lvgl --port COMx

The tree and the SD card are not touched. Unplug and replug without the button, then:

    python host/setup.py ble-pair

In the computer's Bluetooth settings add the device named `Plant-a-seed XXXX` (shown on the dongle's Bluetooth page) and
type the code. Check with `python host/setup.py ble-test`, then power the dongle from a charger. If the dongle shows
"Not connected" instead of "Pairing..." (the program that talks to it restarted), run `ble-pair` again. Claude can walk
you through all of this: the plant-setup skill covers it. Build it yourself with `pio run -d firmware-lvgl`.

## On a Waveshare ESP32-S3-Touch-LCD-2.8

The [ESP32-S3-Touch-LCD-2.8](https://docs.waveshare.com/ESP32-S3-Touch-LCD-2.8) has a 2.8" 320x240 capacitive touch
screen, a battery connector and a motion sensor. It has its own firmware (`firmware-waveshare/`, pins in
`src/board.h`), with everything [on the CYD](#on-a-cyd-esp32-2432s028) except the light on the back, and it can also be
held upright.

    python plant.py --board touch28

![Waveshare screens](docs/waveshare.png)

*Screenshots from the board, with made-up data.*

- **Battery:** the percent at the top of the status page (yellow while plugged in, red under 20%), its voltage under
  **More > Battery**, and a "Low battery" warning at 10%. The voltage is measured; the percent is estimated from it.
  The board does not say whether it is charging: once the green charging light is off, tap the **Battery** row to set
  100%. A computer on USB is detected; a plain charger is only guessed, from the jump in voltage.
- **Eco mode:** on battery and idle for a minute, the screen goes off; a touch or a message from Claude wakes it.
- **Power off:** tap the row twice, or hold the power key for two seconds. Hold the key again to switch on.
- **Four ways up:** wide or upright, with the pages laid out for each. **Screen Orient. Auto** lets the motion sensor
  turn the picture as you turn the board; **Turn screen** (or the BOOT button) turns it a quarter by hand, and switches
  the automatic turning off.
- **SD card** (optional, a second copy of the garden): looked for at start only.

Tried on one V1 board (CST328 touch chip): screen and touch work. Running on the battery alone, power off, the
automatic turning and the upright layouts are new and little tried. The V2 chip (CST3530) is detected too but has not been tried. Flash by hand:
`python host/setup.py flash --board touch28 --port COMx`. To rebuild: `pio run -d firmware-waveshare`, then copy
`bootloader.bin`, `partitions.bin` and `firmware.bin` from `firmware-waveshare/.pio/build/touch28/` to `release/touch28/`.

## On a Waveshare ESP32-S3-Touch-LCD-1.28 (round)

The [ESP32-S3-Touch-LCD-1.28](https://docs.waveshare.com/ESP32-S3-Touch-LCD-1.28) is a 1.28" round 240x240 touch
screen with a motion sensor and a battery connector. It has its own firmware (`firmware-round/`, pins in `src/board.h`)
and its own interface: **every session is a little mascot circling the big one**, its agents beside it. The one that
needs you grows, glows and goes to the top.

    python plant.py --board round128

![Round board screens](docs/round128.png)

*Screenshots from the board, with made-up data.*

| Do this | You get |
|---|---|
| Tap a little mascot, or drag along the rim and let go | That session |
| Hold the big mascot | Today: tasks finished, sessions, plan usage |
| Swipe left or right | PC, usage, garden, settings |

- **Approve on the screen** (optional): **Deny**, or **Hold to allow**.
- **The screensaver** comes by itself, only while Claude is idle. Pick a scene under **Settings > Screensaver**.
- **Motion:** face down, the screen goes off; pick it up and it wakes. **Turn screen** in Settings turns the picture a
  quarter at a time (it does not turn by itself).
- **Battery:** the percent is estimated from the voltage. **Eco mode** and a low battery warning; **Power off** (tap
  twice), and the BOOT button turns it on.
- **Bluetooth:** Settings > Bluetooth > **Start Pairing**, then add the board in the computer's Bluetooth settings and type
  the code.
- **The garden** lives in the chip's own flash. There is no card slot.

Tried on one board: touch, approving from the screen and running on the battery. Turning the screen, face down, power
off and Bluetooth are little tried or not tried. Flash by hand: `python host/setup.py flash --board round128 --port COMx`.
To rebuild: `pio run -d firmware-round`, then copy `bootloader.bin`, `partitions.bin` and `firmware.bin` from
`firmware-round/.pio/build/round128/` to `release/round128/`.

## On a Waveshare RP2040-Touch-LCD-1.28 (round)

The [RP2040-Touch-LCD-1.28](https://www.waveshare.com/wiki/RP2040-Touch-LCD-1.28) is the same round screen on a
Raspberry Pi RP2040. It has its own firmware (`firmware-rp2040/`) with the interface of
[the round ESP32-S3 board](#on-a-waveshare-esp32-s3-touch-lcd-128-round): little mascots circling the big one.

**The chip has no radio, so there is no Bluetooth: it works on the USB cable only.**

    python plant.py --board rp2040-128

Hold **BOOT** while plugging it in (a drive called RPI-RP2 appears); the installer copies one file onto it. There is no
backup from here: Waveshare's demo can be downloaded again from the wiki.

- **Approve on the screen** (optional), the screensaver while Claude is idle, the garden, face down to sleep and four
  ways up work as on the other round board.
- **Battery:** its voltage can only be read while USB is unplugged, so no percentage shows on the cable.
- **Power off** darkens the screen until you touch it; the chip keeps running.

Tried on one board: the screens, the connection to the computer, taps, swipes, the drag around the rim, face down and
the battery. Turning the screen is little tried. Flash by hand: `python host/setup.py flash --board rp2040-128` (with `--port COMx` if it
already runs Plant a seed). To rebuild: `pio run -d firmware-rp2040`, then copy `firmware.uf2` from
`firmware-rp2040/.pio/build/rp2040_128/` to `release/rp2040-128/`.

![Screensavers on the round boards](docs/round.gif)

## On a Guition JC3248W535

The JC3248W535 is an ESP32-S3 board with a 3.5" 480x320 capacitive touch screen, a speaker output, a battery connector
and an SD slot. It has its own firmware (`firmware-jc3248/`, pins in `src/board.h`), with everything
[on the CYD](#on-a-cyd-esp32-2432s028) except the light on the back, drawn for its larger screen. It can also be held
upright.

    python plant.py --board jc3248

![JC3248W535 screens](docs/jc3248.png)

*Screenshots from the board, with made-up data.*

- **Sound,** with a speaker connected: a short signal for a question, a finished task, an error and a low battery, and
  one more if a question has waited two minutes. **More > Sound:** Off, Low or High.
- **Four ways up:** **More > Turn screen** (or the BOOT button) turns it a quarter. There is no motion sensor.
- **Battery:** the percent on the status page and the voltage under **More > Battery**, estimated as on the Waveshare:
  tap the row once the battery is full to set 100%.
- **Eco mode:** on battery and idle for a minute, the screen goes off; a touch or a message from Claude wakes it.
- **Power off:** tap the row twice. The chip sleeps; the BOOT button wakes it.
- **SD card** (optional, a second copy of the garden): looked for at start only.
- **Bluetooth:** pair it on the power it will stay on. The computer collects the board's key in the ten minutes after
  pairing, and a restart in between ends that (forget it on both sides and pair again, or run
  `python host/setup.py ble-key` with the board on USB).

Tried on one board (JC3248W535EN): screen, touch, speaker, Bluetooth, running on the battery, power off and the SD
card. Flash by hand: `python host/setup.py flash --board jc3248 --port COMx`. To rebuild:
`pio run -d firmware-jc3248`, then copy `bootloader.bin`, `partitions.bin` and `firmware.bin` from
`firmware-jc3248/.pio/build/jc3248/` to `release/jc3248/`.

## On a Waveshare ESP32-C6-LCD-1.47

A small, inexpensive board: ESP32-C6, a 1.47" 172x320 screen, one button (BOOT), a coloured light, 4 MB of flash and no
battery. It has its own firmware (`firmware-c6/`), started from the T-Display's screens.

    python plant.py --board c6lcd147

![ESP32-C6-LCD-1.47 screens](docs/c6lcd147.png)

*Screenshots from the board, with made-up data.*

- **Display only,** like the LVGL dongle: it shows what Claude is doing and a card when Claude needs you. You answer on
  the computer.
- **One button.** On the pages: tap = next page, hold 1.5 s on an empty garden = plant. On **More**, the Bluetooth page
  and the screensaver preview: tap = next item, hold = act. A tap past the last line of More goes back to the first page.
- **The light** blinks yellow while Claude needs you, is green for a moment when it finishes and red after an error.
  **More > Status light** switches it off.
- **More:** Back, Screensaver, Bluetooth, Brightness, Status light, Turn screen (four ways up, restarts).
- **Bluetooth:** More > Bluetooth, hold on **Pair**, then add the board in the computer's Bluetooth settings and type the
  code. The computer collects the board's key in the ten minutes after pairing; don't restart the board in between.
- **The garden** lives in the chip's own flash. The card slot is not used.

Tried on one board: screen, button, light and both ways of holding it (by screenshot); Bluetooth has not been tried.
Flash by hand: `python host/setup.py flash --board c6lcd147 --port COMx`. To rebuild (the
[pioarduino](https://github.com/pioarduino/platform-espressif32) platform is fetched by itself): `pio run -d firmware-c6`,
then copy `bootloader.bin`, `partitions.bin` and `firmware.bin` from `firmware-c6/.pio/build/c6lcd147/` to
`release/c6lcd147/`.

## On an M5StickC Plus 1.1

M5Stack's battery stick: ESP32-PICO, a 1.14" 135x240 screen, two buttons, a buzzer, a red light, 4 MB of flash. It has
its own firmware (`firmware-m5/`): the T-Display's screens at three quarters, the garden and scenes of the Guition board.

    python plant.py --board m5plus

![M5StickC Plus 1.1 screens](docs/m5plus.png)

*Screenshots from the board, with made-up data.*

- **Display only,** like the LVGL dongle: it shows what Claude is doing and a card when Claude needs you. You answer on
  the computer.
- **Buttons.** The front button (A): tap = next page, hold 1.5 s on an empty garden = plant. The side button (B): tap =
  previous page. On **More**, B moves the highlight and A acts.
- **Sound and light:** a short beep for a question, a finished task and an error, and the red light blinks while Claude
  needs you. **More > Sound** and **More > Status light** switch them off.
- **Four ways up:** **More > Turn screen** (restarts). The motion sensor is not used.
- **Battery:** percent on the status page, voltage under **More > Battery**, **Eco mode**, and a low battery warning.
  **Power off** (press twice); the power button turns it on.
- **Bluetooth:** More > Bluetooth > **Pair**, then add the board in the computer's Bluetooth settings and type the code.
- **The garden** lives in the chip's own flash.

Tried on one board: screen, both buttons, beep, light, battery, power off, Bluetooth and planting a seed. The installer's
backup and flash steps work on it (the backup takes about seven minutes). To go back to M5Stack's firmware, restore your
backup or use M5Burner. Flash by hand: `python host/setup.py flash --board m5plus --port COMx`. To rebuild:
`pio run -d firmware-m5`, then copy `bootloader.bin`, `partitions.bin` and `firmware.bin` from
`firmware-m5/.pio/build/m5plus/` to `release/m5plus/`.

## On an M5Stack AtomS3

M5Stack's little cube: ESP32-S3, a 0.85" 128x128 square screen, one button (the screen itself), a motion sensor, 8 MB of
flash and no battery. It has its own firmware (`firmware-atoms3/`) and its own layout for a very small square.

    python plant.py --board atoms3

![M5Stack AtomS3 screens](docs/atoms3.png)

*Screenshots from the board, with made-up data.*

- **The first screen** is the mascot inside a ring that follows the square of the screen: the ring is your session
  limit, and the dots under the mascot are your sessions. Then, one click at a time: the **list of sessions** (with their
  agents), **usage**, the **computer**, the **garden** and **More**.
- **One button.** Click = next page, double click = previous page, hold = act (plant a seed, choose a setting). A hold on
  the first screen while Claude works **stops it** at its next step.
- **It answers permissions.** When Claude asks, a click is **Deny** and a hold is **Allow** (a bar fills while you hold).
  A question too long to read on this screen is answered on the computer.
- **Motion:** shake it to wake it, put it face down and it sleeps.
- **More:** screensaver (the scenes and the zen garden, only while Claude is idle), Bluetooth, brightness, turn screen
  (four ways up).
- **Bluetooth:** More > Bluetooth, hold on **Pair**, then add the board in the computer's Bluetooth settings.
- **The garden** lives in the chip's own flash.

To flash it the first time (it runs M5Stack's firmware), hold its side reset button until the green light comes on, then
let go: the board is then in download mode. Tried on one board: screen, button, motion sensor, answers and screensavers
(by screenshot and by hand); Bluetooth has not been tried. There is no backup step: to go back to M5Stack's firmware use
M5Burner. Flash by hand: `python host/setup.py flash --board atoms3 --port COMx`. To rebuild: `pio run -d firmware-atoms3`,
then copy `bootloader.bin`, `partitions.bin`, `boot_app0.bin` and `firmware.bin` from `firmware-atoms3/.pio/build/atoms3/`
to `release/atoms3/`.

## On a LilyGO T-Display S3

![T-Display S3](docs/tdisplay.png)

The same companion on the T-Display S3 (ESP32-S3, 1.9" 170x320 screen, two buttons, battery connector). Nothing is
scaled up, and its code is separate from the dongle's so it can grow with the better screen, two buttons and battery: every page, scene and the garden is drawn for 320x170 and for 170x320, with larger type.

    python plant.py --board tdisplay

- **Display only,** like the LVGL dongle: it shows what Claude is doing, the 5-hour and 7-day usage, free RAM and disk, CPU and
  GPU load, and a card when Claude needs you. You answer on the computer. Bluetooth works the same (`setup.py ble-pair`).
- **Buttons.** BOOT: tap = next page, hold 1.5 s on an empty garden page = plant. The other button: tap = previous page.
  The last page is **More**, laid out like the CYD's: the other button moves the highlight, BOOT acts on it. **Screensaver**
  opens the preview (other button: next, BOOT: keep; all scenes, each scene, or the zen garden), **Bluetooth** opens a page
  with Pair, Forget and Back, **Brightness** (low, mid, high), **Battery** (voltage and percent), **Eco mode**, **Turn screen**
  (restarts), **Power off** (press twice; the reset button turns it on) and **Back**.
- **Several sessions and agents** are listed, like on the CYD, four at a time.
- **Pairing needs no cable:** More > Bluetooth > Pair shows a code; add the board in the computer's Bluetooth settings and type it.
  On Windows the bridge sees the new pairing and fetches the key that locks the link by Bluetooth, within 10 minutes (elsewhere: `python host/setup.py ble-enroll`).
- **Battery:** a bolt and the percent at the top of the status page (yellow while charging, red under 20%), and a
  "Low battery, please charge" message at 10%. The percent is guessed from the voltage; while USB is plugged in the board
  cannot read the battery, so the figure then is an estimate (the red charger light on the board is the real indicator: when it goes off, press the **Battery** row to set 100%).
- **Eco mode:** on battery and idle for a minute, the screen goes off and the processor slows down; Bluetooth keeps
  listening, and a message from Claude, a button or the cable wakes it.
- **A mascot drawn for this screen:** smooth, shaded, with a keyboard, a book, a magnifier and more (`firmware-tdisplay/assets/make_mascot.py`
  draws all 12 animations; they are inside the firmware, nothing to upload). No SD card: the tree lives in the chip's own flash.
  The zen garden is there too.
- Flash by hand: `python host/setup.py flash --board tdisplay --port COMx` (hold BOOT while plugging in). Source: `firmware-tdisplay` (its own code, started from the dongle's; `pio run`).

## The button (first dongle firmware, `--classic`)

| When | Press | Effect |
|---|---|---|
| Permission question | hold 1.2 s | allow |
| Permission question | double tap | deny |
| Permission question | single tap, or nothing for 20 s | answer on the computer |
| Empty garden | hold 1.5 s | plant |
| Otherwise | tap | next page: Claude, monitor, stats, screensaver, garden |
| Otherwise | hold 1.5 s | flip the screen |

The LVGL dongle only has the tap and the hold (above). The CYD keeps its touch screen for answering.

## Before you let the button approve things

It is off unless you say yes in `plant.py` (or run `install.py` without `--no-button`).

- Read the screen before holding. For file edits it shows the file's path, **not the change**.
- Long or tall requests, and ones with characters it can't show, can only be answered on the computer.
- While a question is on the dongle, the computer's own prompt may wait up to 20 seconds. Tap once to hand it over.

## How it works

    Claude Code --hooks, status line--> host/bridge.py (127.0.0.1 only) --USB or Bluetooth--> screen

`hook.py` starts the bridge when a session starts. The bridge only talks to your own computer and the screen.
It serves one screen at a time: the dongle comes first if both are plugged in.
It holds the serial port, so stop it before flashing:

    curl -X POST -H "Content-Type: application/json" -d "{}" http://127.0.0.1:47653/quit

`python host/demo.py` shows every state. Uninstall with `python host/install.py --global --remove`.

## Change it, or plant it elsewhere

- Animations and scenes are plain drawing code in `sprites/` (dongle) and `firmware-cyd/src/scenes.h` (CYD), `firmware-waveshare/src/scenes.h` (Waveshare), `firmware-jc3248/src/scenes.h` (Guition), `firmware-c6/src/scenes.h` (C6), `firmware-m5/src/scenes.h` (M5Stick) and `firmware-lvgl/src/scenes.h` (LVGL dongle, which also draws its garden with them).
  The bigger critter of the touch boards is drawn by `firmware-tdisplay/assets/make_mascot.py`; `assets/make_mascot.py` in
  `firmware-cyd` and `firmware-waveshare` packs it for each.
- Firmware: `cd firmware` (first dongle firmware) or `cd firmware-lvgl` (LVGL and Bluetooth), then `pio run -t upload`
  ([PlatformIO](https://platformio.org)). The CYD's is `firmware-cyd`, the Waveshare's `firmware-waveshare`, the Guition's `firmware-jc3248`, the C6 board's `firmware-c6`, the M5Stick's `firmware-m5`. Copy new `.bin` files to the matching `release/` folder.
- Another board: the screen pins and offsets are at the top of `firmware/src/main.cpp` (and `firmware-lvgl/src/main.cpp`), the SD pins in
  `mountSd()`, the button in `BUTTON`. Layouts assume 160x80. Ports to other hardware are welcome:
  every one is another place for a seed.

## License

**Use it, change it, share it, enjoy it. Don't turn it into a business.**

[MIT with the Commons Clause](LICENSE): free for everyone, including at work, but you may not sell it, nor a
product or paid service whose value comes substantially from it (boards sold with it loaded, for instance).
That makes it source-available rather than open source in the strict sense. The libraries it is built on keep
their own licenses. Versions published before this change were released under plain MIT.

## Credits

Hardware documentation: [ronenkr/Pocket-Dongle-S3](https://github.com/ronenkr/Pocket-Dongle-S3).
Graphics: [LovyanGFX](https://github.com/lovyan03/LovyanGFX) and [LVGL](https://lvgl.io). Bluetooth:
[NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) and [Bleak](https://github.com/hbldh/bleak). Built on
[Arduino-ESP32](https://github.com/espressif/arduino-esp32). Made with Claude.

This is a personal project, not made or endorsed by Anthropic.

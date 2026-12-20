---
name: plant-setup
description: Guided setup of Plant a seed on this computer and a board (CYD ESP32-2432S028, Waveshare ESP32-S3-Touch-LCD-2.8, Waveshare ESP32-S3-Touch-LCD-1.28 (round), Waveshare RP2040-Touch-LCD-1.28 (round), Guition JC3248W535, Waveshare ESP32-C6-LCD-1.47, M5StickC Plus 1.1, M5Stack AtomS3, LilyGO T-Display S3 or the ESP32-S3 dongle) - packages, backup, flashing, Claude Code hooks, tests, Bluetooth. Use when the user asks to set up, install, flash, pair, repair or uninstall the companion.
---

# Guide the user through the setup

You do the typing; the user plugs, looks and touches. Run every step with `python host/setup.py <command>` from
the project folder (`python3` or `py` if `python` is missing). `python host/setup.py -h` lists the commands.
Give flashing, backup and install commands a 10 minute timeout.

How to guide:
- One step at a time. Say in a sentence what you are about to do, then do it. Plain words.
- Ask with the AskUserQuestion tool whenever the answer is theirs: consent, or what they see on the screen.
- **Never report that something works unless a command or the user confirmed it.** If a step fails, show the
  error, diagnose, and do not skip ahead.
- Ask before each of these, every time: flashing, restoring, changing Claude Code settings, letting the screen
  approve permissions.

## 1. Look around
Run `check`. Tell them what you found. Confirm the folder is where they want to keep it: Claude Code will point
to it, so moving it later breaks the link (running `connect` again repairs it). Python 3.8 or newer is needed.
If packages are missing, ask, then run `packages`, then `check` again.

Tested: Windows 11. macOS and Linux are untried: say so. Bluetooth is only known to work on Windows.

## 2. The board
Ask which one: **CYD** (2.8" touch screen), **Waveshare** 2.8" touch board, **LilyGO T-Display S3** (two buttons) or
**dongle** (0.96" screen, one button, SD card). Ask them to plug in
only that one. Run `check` and pick the port.
- No serial device: try another cable (many only charge). A CYD may need the CH340 USB driver.
- Guition JC3248W535 (`--board jc3248`, 3.5" touch, speaker, battery): treat it like the CYD; it turns with **More > Turn screen**. Pair Bluetooth on the power it will stay on.
- Waveshare ESP32-C6-LCD-1.47 (`--board c6lcd147`, 1.47", one button, coloured light, 4 MB): display only; no button needed to flash. `identify` shows ESP32-C6, 4 MB. Tap = next page or item, hold = act; pair under **More > Bluetooth**.
- M5StickC Plus 1.1 (`--board m5plus`, 1.14", two buttons, buzzer, red light, battery, 4 MB): display only; no button needed to flash. `identify` shows ESP32, 4 MB. Front button = next page or act, side button = back or move; pair under **More > Bluetooth**; the power button turns it on.
- M5Stack AtomS3 (`--board atoms3`, 0.85" square 128x128 screen, one button under the screen, motion sensor, 8 MB, no battery): it can answer permissions (click = Deny, hold = Allow). `identify` shows ESP32-S3, 8 MB. To flash it, hold its side reset button until the green light comes on, then let go. Click = next page, double click = back, hold = act; shake wakes it, face down puts it to sleep; pair under **More > Bluetooth**.
- Waveshare ESP32-S3-Touch-LCD-2.8 (`--board touch28`, 2.8" touch, battery): treat it like the CYD (touch, can answer
  permissions, same tests), but it is ESP32-S3 with 16 MB, needs no button to flash, has no light on the back, and
  offers battery, eco mode, power off and screen orientation under More: it works wide or upright (**Screen Orient.
  Auto**, or **Turn screen** by hand). SD card optional, nothing to upload.
- Waveshare ESP32-S3-Touch-LCD-1.28 (`--board round128`, 1.28" **round** touch screen, motion sensor, battery, 16 MB): touch,
  can answer permissions, same tests as the CYD; no button needed to flash; it shows up as a CH343 serial port and
  `identify` shows ESP32-S3, 16 MB. Swipe left or right = pages; tap a little mascot, or drag along the rim = that
  session; hold the big mascot = today's summary. Settings has screen orientation (four ways, by hand), face down
  sleeps, eco mode and power off (BOOT turns it on again). Pair under **Settings > Bluetooth > Start Pairing**.
- Waveshare RP2040-Touch-LCD-1.28 (`--board rp2040-128`): looks like the round ESP32-S3 board but has an RP2040, so **no
  Bluetooth**: USB only. No `identify` or `backup` (say so before flashing; Waveshare's demo can be downloaded again).
  To flash: they hold BOOT while plugging it in (a drive **RPI-RP2** appears), then `flash --board rp2040-128` with no
  port. A board already running Plant a seed needs no button: `flash --board rp2040-128 --port P`. Approving from the
  screen works as on the other touch boards. Do not offer the web flasher or Bluetooth for it.
- LilyGO T-Display S3 (`--board tdisplay`, 170x320, two buttons, no SD): same as `dongle-lvgl` (display only, BOOT while plugging in to flash), the mascot is inside the firmware, nothing else to upload (`plant.py --board tdisplay` does all of it). The other button goes back a page; the last page, More, has the settings (screensaver incl. zen garden, Bluetooth, brightness, eco mode, turn screen, power off).
- Dongle: they must hold its button **while** plugging it in to flash. The `dongle-lvgl` firmware is a display only: it shows
  progress and stats, and draws attention (a card and a flashing bar) when Claude needs them. It never answers permissions.
- CYD: both versions (one micro-USB port, or two USB ports) use the same firmware, which detects the screen
  itself. On a two-port board either port works; if the computer sees nothing, try the other one or a USB-A cable.

**Is it already flashed?** Ask them, and check: `hello --port P`. If it answers `HELLO companion`, the board already runs
Plant a seed (`board=` in the answer, when there, says which). Then **skip the backup and the flashing** and go to
step 4; flash again only if they want to update it. (A dongle may still need `content`: see the end of step 3.)

If it does not answer, run `identify --port P`. Expected: CYD = ESP32, 4 MB; dongle = ESP32-S3, 16 MB; the other boards
as listed above. Anything else: stop.

## 3. Back up, then flash
Two ways to flash; let them choose:
- **Web flasher** (Chrome or Edge, nothing to install): https://osrdesign.github.io/plant-a-seed/flash/ . It makes no
  backup, so offer `backup` first. Stop the bridge if it runs, have them pick their board and leave **Erase device**
  unticked, wait for them to say it finished, then check with `hello`.
- **From here**, with the commands below.

Recommend a backup of what is on the board now (a few minutes; longer for 16 MB): `backup --port P`.
Skip only if they say so, or the board already runs this firmware (`hello --port P` answers).

Ask before writing, saying it replaces the board's firmware: `flash --port P --board cyd|touch28|round128|rp2040-128|jc3248|c6lcd147|m5plus|atoms3|dongle|dongle-lvgl|tdisplay`. For the dongle ask which firmware: `dongle-lvgl` (new screens and
Bluetooth, tried on one board) or `dongle` (the first one, no Bluetooth).
For the dongle, ask them to unplug and replug without the button, find the port again (`check`), then `hello`.

Then ask what they see. CYD or Waveshare: a dark screen with a small orange critter and the tabs Claude, PC, Stats, Garden,
More, right way up and with sensible colours. (Upside down: the BOOT button on the back turns it, or **More > Flip Screen** once you can reach the screen; on the Waveshare it is **Turn screen**.) If it is wrong,
offer `restore --port P --file backup/...`. `hello` reports which screen chip was detected (`screen=ili9341` or
`screen=st7789`): note it if colours or lines look wrong, other board revisions exist.

Dongle only: with a FAT32 microSD card in, run `content` (several minutes).

## 4. Connect Claude Code
If `check` shows hooks installed but `points_here` false, Claude Code is using another copy of the project
(`points_to`). Say which, and ask which copy they want to keep. `connect` from this folder replaces the other
copy's entries; leaving them is fine too, the screen works either way as long as that folder stays.

Explain, then ask each question separately:
1. May the screen **allow or deny** permission requests? Default no. If they are interested, tell them first: they
   must read the screen before approving; for file edits it shows the path, not the change.
   `dongle-lvgl` cannot answer: for it the question is "show on the dongle what Claude is asking for?" (default yes;
   you still answer on the computer). Either way the answer is `--button`.
2. CYD only: show plan usage (Claude Pro or Max)? It sets Claude Code's status line. An existing one is left alone.
3. CYD only: may Claude leave short notes in a jar on the screen? Default no. Each new session is then told about
   the jar, and a note shows in the terminal too, as a last line starting `Jar note:`.

Run `connect` with `--button`, `--statusline` and/or `--notes` as answered. A backup of their settings is written next to it.

## 5. Test
1. `status` must report a link.
2. `demo`, then ask whether they saw the screen go through Hello, Coding, Searching, Running, Done.
3. CYD: ask them to tap the tabs and swipe.
4. CYD (touch): tell them a **harmless test question** will appear and to hold "Hold to allow", then run `ask-test`.
   It must report `allow`. Do it again for deny (tap Deny). If a permission prompt of your own appears on the
   screen first, that is expected when the button may approve.
   `dongle-lvgl` only displays, so there is nothing to answer there: run `ask-test` and ask whether a card
   "? Bash ... answer on the PC" flashed on the dongle (it clears at once, because the computer's own dialog
   takes over; the report says `none`, which is right). The dongle never allows or denies anything.
5. If usage was enabled: it appears on Stats after your next reply. Ask them to check.

## 6. Bluetooth (CYD or `dongle-lvgl`, optional)
Offer it right after flashing the dongle: it is the last step of `plant.py` too. Ask if they want it. The board still
needs power from a charger or power bank. With the board on USB:
- **Dongle:** `ble-pair` does the key and opens pairing for two minutes (the dongle jumps to its Bluetooth page). The
  dongle has no pairing buttons: everything is done from here. If the bridge restarts and the dongle shows
  "Not connected" instead of "Pairing...", run `ble-pair` again.
- **T-Display:** no cable needed: they tap **More > Bluetooth > Pair** on the board, add the board in the computer's Bluetooth
  settings and type the code; on Windows the running bridge then collects the key by itself (elsewhere: `ble-enroll`, within 10 minutes). `ble-test` checks it.
- **CYD:** the same, with **More > Bluetooth > Start Pairing** on the board. Unplug it from the computer first (on USB the
  bridge does not look for Bluetooth boards).
1. Then on the computer they add a Bluetooth device named **Plant-a-seed XXXX** (the exact name is at the top of the
   board's Bluetooth page) and type the six digits shown on the board. Not listed on Windows:
   Bluetooth settings, Devices, "Bluetooth devices discovery" = Advanced.
2. `ble-test` must succeed.
3. To start over: dongle `ble-reset` (it forgets its computers and key, and so does this computer; also remove it in the
   computer's Bluetooth settings), then `ble-pair`. CYD and T-Display: **Forget** on the board erases its key: pair again as above (`ble-key` with it on USB also works).

Several boards can be set up on one computer: repeat these steps with each (each gets its own key, nothing is
lost for the others). Whichever is powered is used. `check` lists them; `ble-forget --board NAME` removes one.
4. Ask them to move the board to a charger, wait 20 seconds, then run `status`: `link` must be `bluetooth`.
   Ask whether the screen is alive.

## 7. Finish
Summarise what was verified and what was skipped. Tell them:
- The bridge starts by itself with Claude Code.
- **The garden is theirs to plant:** Garden tab (dongle: tap the button until the garden, then hold 1.5 s). It grows one
  step for each day they send a prompt. Never plant it for them.
- CYD: More holds the scenes, Bluetooth, the back light and brightness.
- `dongle-lvgl`: one button only: tap = next page (or wake), hold 1.5 s = next orientation of four (landscape, portrait, and both upside down; the board restarts, which takes about two seconds). Tell them this at the end of the setup: the USB port decides which way is easier to read. The screensaver choice is
  `saver all|1..5|zen` with the dongle on USB.
- Uninstall: `python host/install.py --global --remove`.

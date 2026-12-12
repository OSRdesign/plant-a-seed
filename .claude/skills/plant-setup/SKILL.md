---
name: plant-setup
description: Guided setup of Plant a seed on this computer and a board (CYD ESP32-2432S028 or the ESP32-S3 dongle) - packages, backup, flashing, Claude Code hooks, tests, Bluetooth. Use when the user asks to set up, install, flash, pair, repair or uninstall the companion.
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
Ask which one: **CYD** (2.8" touch screen) or **dongle** (0.96" screen, one button, SD card). Ask them to plug in
only that one. Run `check` and pick the port.
- No serial device: try another cable (many only charge). A CYD may need the CH340 USB driver.
- Dongle: they must hold its button **while** plugging it in to flash.
- CYD: both versions (one micro-USB port, or two USB ports) use the same firmware, which detects the screen
  itself. On a two-port board either port works; if the computer sees nothing, try the other one or a USB-A cable.

Run `identify --port P`. Expected: CYD = ESP32, 4 MB; dongle = ESP32-S3, 16 MB. Anything else: stop.

## 3. Back up, then flash
Recommend a backup of what is on the board now (a few minutes; longer for 16 MB): `backup --port P`.
Skip only if they say so, or the board already runs this firmware (`hello --port P` answers).

Ask before writing, saying it replaces the board's firmware: `flash --port P --board cyd|dongle|dongle-lvgl`. For the dongle ask which firmware: `dongle-lvgl` (new screens and
Bluetooth, tried on one board) or `dongle` (the first one, no Bluetooth).
For the dongle, ask them to unplug and replug without the button, find the port again (`check`), then `hello`.

Then ask what they see. CYD: a dark screen with a small orange critter and the tabs Claude, PC, Stats, Garden,
More, right way up and with sensible colours. (Upside down: the BOOT button on the back turns it, or **More > Upside down** once you can reach the screen.) If it is wrong,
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
2. CYD only: show plan usage (Claude Pro or Max)? It sets Claude Code's status line. An existing one is left alone.
3. CYD only: may Claude leave short notes in a jar on the screen? Default no. Each new session is then told about
   the jar, and a note shows in the terminal too, as a last line starting `Jar note:`.

Run `connect` with `--button`, `--statusline` and/or `--notes` as answered. A backup of their settings is written next to it.

## 5. Test
1. `status` must report a link.
2. `demo`, then ask whether they saw the screen go through Hello, Coding, Searching, Running, Done.
3. CYD: ask them to tap the tabs and swipe.
4. Touch or button: tell them a **harmless test question** will appear and what to do (CYD: hold "Hold to allow";
   dongle: hold the button), then run `ask-test`. It must report `allow`. Do it again for deny (CYD: tap Deny;
   dongle: double tap). If a permission prompt of your own appears on the screen first, that is expected when the
   button may approve.
5. If usage was enabled: it appears on Stats after your next reply. Ask them to check.

## 6. Bluetooth (CYD or `dongle-lvgl`, optional)
Ask if they want it. The board still needs power from a charger or power bank. With the board on USB:
1. `ble-key`.
2. CYD: they tap **More > Bluetooth > Pair a computer** on the board. Dongle: they tap to the Bluetooth page and tap
   twice. Either way it is open for two minutes. Then on the computer add a
   Bluetooth device named **Plant-a-seed XXXX** (the exact name is at the top of that page on the board) and type the six digits shown on the board. Not listed on Windows:
   Bluetooth settings, Devices, "Bluetooth devices discovery" = Advanced.
3. `ble-test` must succeed. "Hold to forget" on the board (dongle: hold 4 seconds on the Bluetooth page) erases its key
   too: after using it, do step 1 again.

Several boards can be set up on one computer: repeat these steps with each (each gets its own key, nothing is
lost for the others). Whichever is powered is used. `check` lists them; `ble-forget --board NAME` removes one.
4. Ask them to move the board to a charger, wait 20 seconds, then run `status`: `link` must be `bluetooth`.
   Ask whether the screen is alive.

## 7. Finish
Summarise what was verified and what was skipped. Tell them:
- The bridge starts by itself with Claude Code.
- **The garden is theirs to plant:** Garden tab (dongle: tap the button until the garden), then hold. It grows one
  step for each day they send a prompt. Never plant it for them.
- CYD: More holds the scenes, Bluetooth, the back light and brightness.
- `dongle-lvgl`: two taps on the screensaver page choose the scene to keep (all, one, or the zen garden).
- Uninstall: `python host/install.py --global --remove`.

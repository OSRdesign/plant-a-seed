"""Find and open the companion: the S3 dongle on USB first, then a CYD on USB, then a CYD over BLE."""
import time

import serial
from serial.tools import list_ports

from blelink import open_ble

DONGLE = (0x303A, 0x1001)  # ESP32-S3 built-in USB serial
CYD = (0x1A86, 0x7523)     # CH340 serial chip (also on many other boards: the greeting decides)
M5 = ((0x0403, 0x6001), (0x1A86, 0x55D4))  # M5StickC Plus: FTDI, or CH9102 on later ones
ROUND = (0x1A86, 0x55D3)  # Waveshare ESP32-S3-Touch-LCD-1.28: a CH343 serial chip
SERIAL_CHIPS = (CYD, ROUND) + M5  # serial chips that restart their board when DTR and RTS move
PICO = (0x2E8A, 0x000A)    # RP2040's own USB: Waveshare RP2040-Touch-LCD-1.28


def find_ports():
    ports = list(list_ports.comports())
    return [p for wanted in (DONGLE, PICO) + SERIAL_CHIPS for p in ports if (p.vid, p.pid) == wanted]


RETRY_AFTER = 600   # seconds before a port that did not answer is tried again
_silent = {}        # port -> when it last stayed silent


def greet(info, lines_low=True, tries=5):
    """Say hello on one port. With lines_low the DTR and RTS lines stay low, so opening the port does not
    restart a board on the same USB id (another ESP32-S3 on the desk): a restart is what its owner would notice."""
    try:
        s = serial.Serial()
        s.port, s.baudrate, s.timeout, s.write_timeout = info.device, 115200, 0.2, 2
        if lines_low or (info.vid, info.pid) in SERIAL_CHIPS:
            s.dtr = s.rts = False  # do not restart the board
        s.open()
        for _ in range(tries):
            s.reset_input_buffer()
            s.write(b"?\n")
            end = time.time() + 0.6
            while time.time() < end:
                if s.readline().startswith(b"HELLO companion"):
                    return s
        s.close()
    except (serial.SerialException, OSError):
        pass
    return None


def open_usb():
    ports = find_ports()
    for name in [n for n in _silent if n not in {p.device for p in ports}]:
        del _silent[name]  # unplugged: a board plugged in again gets a fresh start
    for info in ports:
        quiet = _silent.get(info.device)
        if quiet and time.time() - quiet < RETRY_AFTER:
            continue
        s = greet(info, tries=5 if quiet else 12)  # a board just plugged in may still be starting
        if not s and not quiet and (info.vid, info.pid) not in SERIAL_CHIPS:
            # Some dongles only answer with the lines as the operating system leaves them: once per plug-in.
            s = greet(info, lines_low=False)
        if s:
            _silent.pop(info.device, None)
            return s
        _silent[info.device] = time.time()
    return None


def open_dongle():
    """Return an open link to the companion, or None."""
    return open_usb() or open_ble()

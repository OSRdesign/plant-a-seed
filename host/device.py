"""Find and open the companion: the S3 dongle on USB first, then a CYD on USB, then a CYD over BLE."""
import time

import serial
from serial.tools import list_ports

from blelink import open_ble

DONGLE = (0x303A, 0x1001)  # ESP32-S3 built-in USB serial
CYD = (0x1A86, 0x7523)     # CH340 serial chip (also on many other boards: the greeting decides)


def find_ports():
    ports = list(list_ports.comports())
    return [p for wanted in (DONGLE, CYD) for p in ports if (p.vid, p.pid) == wanted]


def greet(info):
    try:
        s = serial.Serial()
        s.port, s.baudrate, s.timeout, s.write_timeout = info.device, 115200, 0.2, 2
        if (info.vid, info.pid) == CYD:
            s.dtr = s.rts = False  # do not restart the board
        s.open()
        for _ in range(5):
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
    for info in find_ports():
        s = greet(info)
        if s:
            return s
    return None


def open_dongle():
    """Return an open link to the companion, or None."""
    return open_usb() or open_ble()

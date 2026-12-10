"""Find and open the dongle's serial port."""
import time

import serial
from serial.tools import list_ports

VID, PID = 0x303A, 0x1001  # ESP32-S3 built-in USB serial


def find_port():
    for p in list_ports.comports():
        if p.vid == VID and p.pid == PID:
            return p.device
    return None


def open_dongle():
    """Return an open port that answered as the companion, or None."""
    port = find_port()
    if not port:
        return None
    try:
        s = serial.Serial(port, 115200, timeout=0.2, write_timeout=2)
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

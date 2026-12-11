"""The CYD over BLE, with the same write / readline / close as a serial port.

Needs: pip install bleak, the board paired in the computer's Bluetooth settings, and host/ble_setup.py
run once over USB. The board must prove it holds the key before anything is sent to it, and its
permission answers must be signed with it.
"""
import asyncio
import hashlib
import hmac
import json
import queue
import secrets
import threading
from pathlib import Path

CONFIG = Path(__file__).parent / "ble.json"
RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"


def sign(key, message):
    return hmac.new(key, message.encode(), hashlib.sha256).hexdigest()[:32]


def load_config():
    try:
        data = json.loads(CONFIG.read_text())
        return data["address"], bytes.fromhex(data["key"])
    except (OSError, ValueError, KeyError):
        return None


class BleLink:
    def __init__(self, address, key):
        self.key = key
        self.lines = queue.Queue()
        self.alive = False
        self._buffer = b""
        self._loop = asyncio.new_event_loop()
        self._out = None
        self._ready = threading.Event()
        threading.Thread(target=self._run, args=(address,), daemon=True).start()
        self._ready.wait(30)

    # ---- the Bluetooth thread

    def _run(self, address):
        try:
            self._loop.run_until_complete(self._session(address))
        except Exception:
            pass
        finally:
            self.alive = False
            self._ready.set()

    def _received(self, _, data):
        self._buffer += bytes(data)
        while b"\n" in self._buffer:
            line, self._buffer = self._buffer.split(b"\n", 1)
            self.lines.put(line + b"\n")
        self._buffer = self._buffer[-500:]

    async def _write(self, client, data):
        size = max(20, min(180, client.mtu_size - 3))
        for i in range(0, len(data), size):
            await asyncio.wait_for(client.write_gatt_char(RX, data[i:i + size], response=True), 5)

    async def _session(self, address):
        from bleak import BleakClient, BleakScanner

        device = await BleakScanner.find_device_by_address(address, timeout=6)
        if not device:
            return
        async with BleakClient(device, timeout=15) as client:
            await client.start_notify(TX, self._received)
            nonce = secrets.token_hex(16)
            await self._write(client, f"AUTH\t{nonce}\n".encode())
            expected = f"AUTH\t{sign(self.key, 'A|' + nonce)}".encode()
            for _ in range(60):  # up to 3 s for the proof
                await asyncio.sleep(0.05)
                if not self.lines.empty() and self.lines.get().strip() == expected:
                    break
            else:
                return
            self._out = asyncio.Queue()
            self.alive = True
            self._ready.set()
            while client.is_connected and self.alive:
                try:
                    data = await asyncio.wait_for(self._out.get(), 1)
                except asyncio.TimeoutError:
                    continue
                if data is None:
                    break
                await self._write(client, data)

    # ---- what the bridge uses

    def write(self, data):
        if not self.alive or self._out.qsize() > 100:
            raise OSError("wireless link lost")
        self._loop.call_soon_threadsafe(self._out.put_nowait, data)

    def readline(self):
        """One verified line, or b"" after 0.2 s. Unsigned permission answers are thrown away."""
        try:
            line = self.lines.get(timeout=0.2)
        except queue.Empty:
            if not self.alive:
                raise OSError("wireless link lost")
            return b""
        parts = line.decode("ascii", "replace").strip().split("\t")
        if parts[0] == "D":
            if len(parts) != 4 or not hmac.compare_digest(parts[3], sign(self.key, f"D|{parts[1]}|{parts[2]}")):
                return b""
            return ("\t".join(parts[:3]) + "\n").encode()
        return line

    def close(self):
        if self.alive:
            self.alive = False
            self._loop.call_soon_threadsafe(self._out.put_nowait, None)


def open_ble():
    """Return a connected, verified BleLink, or None."""
    config = load_config()
    if not config:
        return None
    try:
        import bleak  # noqa: F401
    except ImportError:
        return None
    link = BleLink(*config)
    return link if link.alive else None

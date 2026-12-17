"""The CYD over BLE, with the same write / readline / close as a serial port.

Needs: pip install bleak, the board paired in the computer's Bluetooth settings, and host/ble_setup.py
run once over USB. Several boards can be set up: each has its own key, and whichever is powered is used
(the last one used first, if several are). The board must prove it holds the key before anything is sent to it, and its
permission answers must be signed with it.
"""
import asyncio
import hashlib
import hmac
import json
import queue
import secrets
import threading
import time
from pathlib import Path

CONFIG = Path(__file__).parent / "ble.json"
RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"


def sign(key, message):
    return hmac.new(key, message.encode(), hashlib.sha256).hexdigest()[:32]


def name_of(address):
    """The name the board advertises: the end of its address tells the boards apart."""
    return "Plant-a-seed " + address.replace(":", "")[-4:].upper()


def load_boards():
    """{address: key} of the boards set up on this computer, the preferred one first."""
    try:
        data = json.loads(CONFIG.read_text())
        entries = data["boards"] if "boards" in data else [data]  # earlier versions kept a single board
        return {e["address"].upper(): bytes.fromhex(e["key"]) for e in entries}
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        return {}


def save_boards(boards):
    temporary = CONFIG.with_suffix(".tmp")
    temporary.write_text(json.dumps({"boards": [{"address": a, "key": k.hex()} for a, k in boards.items()]}))
    temporary.replace(CONFIG)


def remember(address, key):
    """Add a board, or move it to the front."""
    boards = load_boards()
    boards.pop(address.upper(), None)
    save_boards({address.upper(): key, **boards})


def forget(name):
    """Remove the board whose name or address ends with this. Returns the names removed."""
    wanted = name.replace(":", "").replace(" ", "").upper()
    boards = load_boards()
    gone = [a for a in boards if a.replace(":", "").endswith(wanted[-4:])] if len(wanted) >= 4 else []
    save_boards({a: k for a, k in boards.items() if a not in gone})
    return [name_of(a) for a in gone]


class BleLink:
    def __init__(self, boards):
        self.key = self.address = None
        self.silent = False  # reached a board that could not prove it holds the key
        self.unproven = []  # the addresses of those boards
        self.lines = queue.Queue()
        self.alive = False
        self._buffer = b""
        self._loop = asyncio.new_event_loop()
        self._out = None
        self._ready = threading.Event()
        threading.Thread(target=self._run, args=(boards,), daemon=True).start()
        self._ready.wait(60)

    # ---- the Bluetooth thread

    def _run(self, boards):
        try:
            self._loop.run_until_complete(self._find(boards))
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

    async def _find(self, boards):
        from bleak import BleakScanner

        present, preferred = {}, next(iter(boards))

        def seen(device, _):
            if device.address.upper() in boards:
                present[device.address.upper()] = device
            return device.address.upper() == preferred  # stop at once for it, else listen for the others

        await BleakScanner.find_device_by_filter(seen, timeout=6)
        for address, key in boards.items():
            if address in present:
                self.address, self.key, self._buffer, self.lines = address, key, b"", queue.Queue()
                try:
                    await self._session(present[address])
                except Exception:
                    if self._ready.is_set():
                        raise  # the link was up: let it be reported as lost
                if self._ready.is_set():
                    return

    async def _session(self, device):
        from bleak import BleakClient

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
                self.silent = True
                self.unproven.append(self.address)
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


class _Done(Exception):
    pass


_tried = {}  # address -> when enrolling was last tried: a board that is not offering a key is left alone for a while
_scanned = 0


async def _paired_query():
    try:
        from winrt.windows.devices.bluetooth import BluetoothLEDevice  # newer bleak
        from winrt.windows.devices.enumeration import DeviceInformation
    except ImportError:
        from bleak_winrt.windows.devices.bluetooth import BluetoothLEDevice
        from bleak_winrt.windows.devices.enumeration import DeviceInformation
    selector = BluetoothLEDevice.get_device_selector_from_pairing_state(True)
    find = getattr(DeviceInformation, "find_all_async_aqs_filter", None)
    found = await (find(selector) if find else DeviceInformation.find_all_async(selector, []))
    return {d.id.split("-")[-1].upper(): d.name for d in found}


def paired_boards():
    """{address: name} of the boards paired in Windows' settings, or None where that cannot be asked."""
    try:
        devices = asyncio.run(_paired_query())
    except Exception:
        return None
    return {a: n for a, n in devices.items() if n.startswith("Plant-a-seed")}


def _log(address, what):
    """The last enrolling attempts, to see why a board was not picked up (never the key)."""
    try:
        path = CONFIG.with_name("ble.log")
        old = path.read_text().splitlines()[-40:] if path.exists() else []
        path.write_text("\n".join(old + [f"{time.strftime('%H:%M:%S')} {name_of(address)}: {what}"]) + "\n")
    except OSError:
        pass


def _require_pairing(client):
    """Make Windows itself insist on the encrypted link of a pairing with a code for what follows. The board asks for
    it anyway, but an imitation of a board would not."""
    try:
        from winrt.windows.devices.bluetooth.genericattributeprofile import GattProtectionLevel  # newer bleak
    except ImportError:
        from bleak_winrt.windows.devices.bluetooth.genericattributeprofile import GattProtectionLevel
    for uuid in (RX, TX):
        characteristic = client.services.get_characteristic(uuid).obj
        characteristic.protection_level = GattProtectionLevel.ENCRYPTION_AND_AUTHENTICATION_REQUIRED


async def _enroll_scan(paired, lost):
    from bleak import BleakClient, BleakScanner

    known, got = load_boards(), []
    found = await BleakScanner.discover(timeout=6)
    for device in found:
        address = device.address.upper()
        if not (device.name or "").startswith("Plant-a-seed") or (address in known and address not in lost) or (paired is not None and address not in paired):
            continue
        if time.time() - _tried.get(address, 0) < 60:
            continue
        _tried[address] = time.time()
        lines = queue.Queue()
        buffer = b""

        def received(_, data):
            nonlocal buffer
            buffer += bytes(data)
            while b"\n" in buffer:
                line, buffer = buffer.split(b"\n", 1)
                lines.put(line.decode("ascii", "replace").strip())

        try:
            async with BleakClient(device, timeout=15) as client:
                if address in known:  # replacing a key: never over a link an imitation could offer
                    _require_pairing(client)
                await client.start_notify(TX, received)
                await asyncio.wait_for(client.write_gatt_char(RX, b"ENROLL\n", response=True), 20)
                for _ in range(80):  # up to 4 s
                    await asyncio.sleep(0.05)
                    while not lines.empty():
                        parts = lines.get().split("\t")
                        if parts[0] == "ENROLL" and len(parts) == 2 and len(parts[1]) == 64:
                            remember(address, bytes.fromhex(parts[1]))
                            got.append(address)
                            _tried.pop(address, None)
                            raise _Done
            _log(address, "no key offered (pairing done more than 10 minutes ago?)")
        except _Done:
            _log(address, "key received")
        except Exception as error:
            _log(address, f"{type(error).__name__}: {error}")
    return got


def enroll(force=False, paired=None, lost=()):
    """Collect the key from a board that has just been paired with its six-digit code (no cable needed).
    Returns the names of the boards added. Quiet and rate-limited unless `force`.
    `lost` are boards set up before that no longer prove they hold their key: paired ones may hand over a new one."""
    global _scanned
    if not force and time.time() - _scanned < 30:
        return []
    _scanned = time.time()
    if force:
        _tried.clear()
    try:
        import bleak  # noqa: F401

        paired = paired if paired is not None else paired_boards()
        lost = set(lost) & set(paired or ())  # without the list of paired boards, no key is ever replaced
        return [name_of(a) for a in asyncio.run(_enroll_scan(paired, lost))]
    except Exception:
        return []


no_proof = False  # set when the last attempt reached a board that does not hold its key


def open_ble(only=None):
    """Return a connected, verified BleLink to one of the boards (or to this one), or None."""
    global no_proof
    paired = None if only else paired_boards()
    # A board just paired in Windows' settings hands over its key. Only paired boards are ever touched on our own:
    # connecting to another one would make Windows ask for its code out of nowhere.
    if paired and set(paired) - set(load_boards()):
        enroll(paired=paired)
    boards = load_boards()
    if only:
        boards = {a: k for a, k in boards.items() if a == only}
    elif paired is not None:
        boards = {a: k for a, k in boards.items() if a in paired}
    if not boards:
        return None
    try:
        import bleak  # noqa: F401
    except ImportError:
        return None
    link = BleLink(boards)
    no_proof = link.silent
    if not link.alive:
        if paired and link.unproven:  # forgot its key, then paired again: the new key is picked up next time
            enroll(paired=paired, lost=link.unproven)
        return None
    if next(iter(load_boards()), None) != link.address:
        remember(link.address, link.key)
    return link

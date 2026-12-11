"""Today as a strip: when Claude worked and when it was waiting for you. Kept on this computer (ribbon.json)."""
import json
import time
from pathlib import Path

FILE = Path(__file__).parent / "ribbon.json"
SLOTS = 144         # ten minutes each, two pixels wide on the screen
ENOUGH = 30         # seconds within a slot before it gets a colour
SAVE_EVERY = 60


class Ribbon:
    def __init__(self, file=FILE):
        self.file, self.saved = file, 0.0
        try:
            self.data = json.loads(file.read_text())
            assert len(self.data["work"]) == len(self.data["wait"]) == SLOTS
        except (OSError, ValueError, KeyError, TypeError, AssertionError):
            self.data = {"day": ""}

    def today(self, now):
        """The slot for this moment, starting an empty strip on a new day."""
        local = time.localtime(now)
        day = time.strftime("%Y%m%d", local)
        if self.data["day"] != day:
            self.data = {"day": day, "work": [0] * SLOTS, "wait": [0] * SLOTS}
        return (local.tm_hour * 60 + local.tm_min) * SLOTS // 1440

    def add(self, kind, seconds, now=None):
        """kind: "work", "wait" or None."""
        now = now or time.time()
        slot = self.today(now)
        if kind:
            self.data[kind][slot] = round(self.data[kind][slot] + seconds, 1)
            if now - self.saved >= SAVE_EVERY:
                self.saved = now
                try:
                    self.file.write_text(json.dumps(self.data))
                except OSError:
                    pass

    def fields(self, now=None):
        """(minutes worked, minutes waiting, one character per slot, the present slot)."""
        slot = self.today(now or time.time())
        work, wait = self.data["work"], self.data["wait"]
        strip = "".join("." if w + y < ENOUGH else "w" if w >= y else "y" for w, y in zip(work, wait))
        return int(sum(work) // 60), int(sum(wait) // 60), strip, slot

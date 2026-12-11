"""Notes from Claude, for the jar on the CYD's garden page. Kept on this computer only, in notes.json."""
import json
import re
import time
from pathlib import Path

FILE = Path(__file__).parent / "notes.json"
KEEP = 50       # on the computer
SHOWN = 12      # on the screen
LENGTH = 140    # characters that fit on the screen's card
LINE = re.compile(r"^[\s>*_]*Jar note[*_]*:[*_]*\s*(.+?)[\s*_]*$", re.I)
PLAIN = str.maketrans({"‘": "'", "’": "'", "“": '"', "”": '"', "–": "-", "—": "-",
                       "…": "..."})


class Jar:
    def __init__(self, file=FILE):
        self.file = file
        try:
            self.notes = json.loads(file.read_text(encoding="utf-8"))  # oldest first: {at, project, text}
        except (OSError, ValueError):
            self.notes = []

    def add(self, reply, project, now=None):
        """Keep the note if the reply ends with one. Returns True when the jar changed."""
        last = str(reply or "").rstrip().rsplit("\n", 1)[-1]
        found = LINE.match(last)
        if not found:
            return False
        text = found.group(1).translate(PLAIN)
        if len(text) > LENGTH:
            text = text[:LENGTH - 3].rstrip() + "..."
        if self.notes and self.notes[-1]["text"] == text:
            return False
        now = int(now or time.time())
        if self.notes:
            now = max(now, self.notes[-1]["at"] + 1)  # the time is also the note's number
        self.notes = (self.notes + [{"at": now, "project": project, "text": text}])[-KEEP:]
        try:
            self.file.write_text(json.dumps(self.notes, indent=1), encoding="utf-8")
        except OSError:
            pass
        return True

    def head(self):
        """(how many the screen should hold, number of the newest one)."""
        return min(len(self.notes), SHOWN), self.notes[-1]["at"] if self.notes else 0

    def messages(self, clean):
        """One (index, count, newest, label, text) per note, newest first."""
        count, newest = self.head()
        for i, note in enumerate(reversed(self.notes[-SHOWN:])):
            when = time.strftime("%d/%m %H:%M", time.localtime(note["at"]))
            label = f'{when}  {clean(note["project"], 20)[0]}'.strip()
            yield i, count, newest, label, clean(note["text"].translate(PLAIN), LENGTH)[0]

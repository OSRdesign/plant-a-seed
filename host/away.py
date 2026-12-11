"""While you were away: notices that you left, and what happened until you came back.

"Away" is a quarter of an hour without keyboard or mouse. Where that cannot be read (not Windows), it is a
quarter of an hour without a prompt. Nothing is saved.
"""
import sys
import time

AWAY_AFTER = 900
SHOW_FOR = 1800     # after you are back, the recap waits this long for a touch


def idle_seconds():
    """Seconds since the last key or mouse movement, or None where that is not known."""
    if sys.platform != "win32":
        return None
    import ctypes

    class Last(ctypes.Structure):
        _fields_ = [("size", ctypes.c_uint), ("tick", ctypes.c_uint)]

    last = Last(ctypes.sizeof(Last), 0)
    if not ctypes.windll.user32.GetLastInputInfo(ctypes.byref(last)):
        return None
    return ((ctypes.windll.kernel32.GetTickCount() - last.tick) & 0xFFFFFFFF) / 1000


class Away:
    def __init__(self, now=None):
        self.seen = now or time.time()  # last sign of you that did not come from the keyboard
        self.since = 0                  # when you left (0: you are here)
        self.back = 0                   # when you returned
        self.finished = []              # (time, project)
        self.limit = []                 # (time, percent of the session limit)

    def tick(self, idle, percent, now=None):
        now = now or time.time()
        if percent >= 0 and (not self.limit or self.limit[-1][1] != percent):
            self.limit = (self.limit + [(now, percent)])[-200:]
        last = self.seen if idle is None else max(self.seen, now - idle)
        if now - last >= AWAY_AFTER:
            if not self.since or self.back:
                self.since, self.back = last, 0
        elif self.since and not self.back and last > self.since + 5:
            self.back = now
        if self.back and now - self.back > SHOW_FOR:
            self.since = self.back = 0

    def user(self, now=None):
        """A prompt, or a touch on the screen."""
        self.seen = now or time.time()
        if self.since and not self.back:
            self.back = self.seen

    def done(self, project, now=None):
        self.finished = (self.finished + [(now or time.time(), project)])[-200:]

    def dismiss(self, now=None):
        """The recap was read on the screen."""
        self.seen = now or time.time()
        self.since = self.back = 0

    def fields(self, waiting, now=None):
        """[number, minutes away, tasks, projects, who needs you, limit before, limit now], or [0]."""
        if not self.since:
            return [0]
        end = self.back or now or time.time()
        tasks = [name for at, name in self.finished if self.since <= at <= end]
        if not tasks and not waiting:
            return [0]
        before = [p for at, p in self.limit if at <= self.since]
        names = ", ".join(dict.fromkeys(n for n in tasks if n))
        return [int(self.since), int((end - self.since) // 60), len(tasks), names, ", ".join(waiting),
                before[-1] if before else -1, self.limit[-1][1] if self.limit else -1]

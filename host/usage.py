"""Remember the latest usage figures from the status line, turn them into the screen's U message, and
forecast when the session limit will be reached at the present pace."""
import json
import time
from pathlib import Path

FILE = Path(__file__).parent / "usage.json"
DAYS = ("Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday")
PACE_OVER = 1800     # the pace is measured over the last half hour
PACE_NEEDS = 600     # and needs at least ten minutes of figures
PACE_POINTS = 2      # and a rise of at least two percent


def number(value, default=-1):
    return value if isinstance(value, (int, float)) and not isinstance(value, bool) else default


def section(data, key):
    value = data.get(key)
    return value if isinstance(value, dict) else {}


class Usage:
    def __init__(self, path=FILE):
        self.path = path
        try:
            self.data = json.loads(path.read_text())
        except (OSError, ValueError):
            self.data = {}

    def update(self, payload, now=None):
        """Merge one status line payload. Limits are absent until a session's first reply: keep the old ones."""
        now = now or time.time()
        limits = section(payload, "rate_limits")
        for key in ("five_hour", "seven_day"):
            window = section(limits, key)
            if number(window.get("used_percentage")) >= 0:
                self.data[key] = {"pct": window["used_percentage"], "resets": number(window.get("resets_at")), "at": now}
        self.record(now)
        cost = section(payload, "cost")
        self.data["session"] = {
            "model": str(section(payload, "model").get("display_name") or ""),
            "ctx": number(section(payload, "context_window").get("used_percentage")),
            "cost": number(cost.get("total_cost_usd")),
            "added": number(cost.get("total_lines_added"), 0),
            "removed": number(cost.get("total_lines_removed"), 0),
            "ms": number(cost.get("total_duration_ms")),
        }
        try:
            self.path.write_text(json.dumps(self.data))
        except OSError:
            pass

    def record(self, now):
        """Keep how the session percentage moved, for as long as the current window lasts."""
        w = self.data.get("five_hour")
        if not w or w["at"] != now:
            return
        history = self.data.get("history", [])
        if history and (history[-1][2] != w["resets"] or w["pct"] < history[-1][1]):
            history = []  # a new window
        if not history or now - history[-1][0] >= 60 or w["pct"] != history[-1][1]:
            history.append([now, w["pct"], w["resets"]])
        # one figure older than the half hour is kept: it says where the half hour started
        while len(history) > 2 and history[1][0] <= now - PACE_OVER:
            history.pop(0)
        self.data["history"] = history

    def forecast(self, now=None):
        """When 100% would be reached, if that is before the window resets. Otherwise None."""
        now = now or time.time()
        w, history = self.data.get("five_hour"), self.data.get("history")
        if not w or not history or w["resets"] <= now or history[-1][2] != w["resets"] or w["pct"] >= 100:
            return None
        since = now - PACE_OVER
        earlier = [h for h in history if h[0] <= since]
        start, base = (since, earlier[-1][1]) if earlier else (history[0][0], history[0][1])
        rise = w["pct"] - base  # measured up to now, so a pause slows the pace by itself
        if now - start < PACE_NEEDS or rise < PACE_POINTS:
            return None
        full = now + (100 - w["pct"]) * (now - start) / rise
        return full if full < w["resets"] else None

    def forecast_fields(self, now=None):
        """The fields after "F": clock time the limit is reached and minutes until then, or empty and -1."""
        now = now or time.time()
        full = self.forecast(now)
        if full is None:
            return "", -1
        t = time.localtime(full)
        return f"{t.tm_hour:02}:{t.tm_min:02}", int((full - now) // 60)

    def fields(self, clean, now=None):
        """The fields after "U". A window whose reset time has passed is unknown again."""
        now = now or time.time()

        def window(key):
            w = self.data.get(key)
            if not w or 0 <= w["resets"] <= now:
                return -1, -1, "", -1
            pct = round(w["pct"])
            left = int(w["resets"] - now) if w["resets"] >= 0 else -1
            when = ""
            if w["resets"] >= 0:
                t = time.localtime(w["resets"])
                day = "today" if t[:3] == time.localtime(now)[:3] else DAYS[t.tm_wday]
                when = f"{day} {t.tm_hour:02}:{t.tm_min:02}"
            return pct, left, when, int(now - w["at"])

        s_pct, s_left, _, s_age = window("five_hour")
        w_pct, _, w_when, w_age = window("seven_day")
        info = self.data.get("session", {})
        cost, ms, ctx = info.get("cost", -1), info.get("ms", -1), info.get("ctx", -1)
        return (s_pct, s_left, w_pct, w_when, max(s_age, w_age), clean(info.get("model", ""), 24)[0],
                round(ctx) if ctx >= 0 else -1, f"{cost:.2f}" if cost >= 0 else "",
                int(info.get("added", 0)), int(info.get("removed", 0)), int(ms // 60000) if ms >= 0 else -1)

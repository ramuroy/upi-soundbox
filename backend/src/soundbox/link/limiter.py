"""Rate limits of the device link, held in memory (one process, architecture section 5.1)."""

from __future__ import annotations

from collections import deque
from collections.abc import Callable

MAX_TRACKED_KEYS = 50_000


class FailureLimiter:
    """Counts recent failures per key in a sliding window."""

    def __init__(self, *, limit: int, window: float, monotonic: Callable[[], float]) -> None:
        self._limit = limit
        self._window = window
        self._monotonic = monotonic
        self._failures: dict[str, deque[float]] = {}

    def blocked(self, key: str) -> bool:
        """True once `limit` failures have been recorded for `key` inside the window."""
        times = self._failures.get(key)
        if times is None:
            return False
        self._drop_old(key, times)
        return len(times) >= self._limit

    def record(self, key: str) -> None:
        if key not in self._failures and len(self._failures) >= MAX_TRACKED_KEYS:
            self._prune()
        times = self._failures.setdefault(key, deque(maxlen=self._limit))
        times.append(self._monotonic())

    def _drop_old(self, key: str, times: deque[float]) -> None:
        horizon = self._monotonic() - self._window
        while times and times[0] <= horizon:
            times.popleft()
        if not times:
            del self._failures[key]

    def _prune(self) -> None:
        """Forget expired keys; if an attacker has filled the table anyway, start over."""
        for key in list(self._failures):
            self._drop_old(key, self._failures[key])
        if len(self._failures) >= MAX_TRACKED_KEYS:
            self._failures.clear()


class FrameBudget:
    """Frames that one session may send: some at once, then a steady rate."""

    def __init__(self, *, burst: int, rate: float, monotonic: Callable[[], float]) -> None:
        self._burst = burst
        self._rate = rate
        self._monotonic = monotonic
        self._left = float(burst)
        self._at = monotonic()

    def take(self) -> float:
        """Count one frame. Returns the seconds to wait before it may be read."""
        now = self._monotonic()
        self._left = min(self._burst, self._left + (now - self._at) * self._rate) - 1
        self._at = now
        return max(0.0, -self._left / self._rate)

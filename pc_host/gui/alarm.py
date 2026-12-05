"""Heart-rate alarm logic shared by the GUI (Qt independent).

Two things live here:

* :class:`HeartRateAlarmEvaluator` mirrors the device rule in
  ``firmware/services/alarm.c``: below 50 BPM or above 120 BPM is out of range,
  three consecutive out-of-range updates confirm the alarm, and it clears only
  after the rate returns at least 5 BPM inside the limit (hysteresis).
* :class:`AlarmTracker` turns one frame's ``hr_x10`` and the device alarm bit
  into the state the window displays.

The current firmware carries ``ECG_FLAG_ALARM_ACTIVE`` (protocol bit 2,
``FrameFlags.HR_ALARM``) in both status and waveform frames, so the GUI uses
the device state as the source of truth.  ``AlarmTracker`` can also be driven
with ``device_alarm=None``; then the local evaluator above is used, which is
the documented fallback for a stream without that flag.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Optional

from ..protocol import HR_INVALID

# ---------------------------------------------------------------------------
# Defaults: keep these in sync with firmware/config/board_config.h
# ---------------------------------------------------------------------------

ALARM_LOW_BPM = 50
ALARM_HIGH_BPM = 120
ALARM_HYSTERESIS_BPM = 5
ALARM_CONFIRM_COUNT = 3

ALARM_KIND_NONE = "none"
ALARM_KIND_INVALID = "invalid"
ALARM_KIND_NORMAL = "normal"
ALARM_KIND_HIGH = "high"
ALARM_KIND_LOW = "low"

_ALARM_LABELS = {
    ALARM_KIND_NONE: "无数据",
    ALARM_KIND_INVALID: "心率无效",
    ALARM_KIND_NORMAL: "心率有效",
    ALARM_KIND_HIGH: "心率过高",
    ALARM_KIND_LOW: "心率过低",
}


def _format_bpm(hr_x10: Optional[int]) -> str:
    if hr_x10 is None:
        return "—"
    return "%g" % (hr_x10 / 10.0)


@dataclass(frozen=True)
class AlarmStatus:
    """One display result: kind plus the heart rate that produced it."""

    kind: str
    hr_x10: Optional[int] = None

    @property
    def hr_bpm(self) -> Optional[float]:
        if self.hr_x10 is None or self.hr_x10 == HR_INVALID:
            return None
        return self.hr_x10 / 10.0

    @property
    def active(self) -> bool:
        """True only for a confirmed high/low alarm (not invalid/no data)."""

        return self.kind in (ALARM_KIND_HIGH, ALARM_KIND_LOW)

    @property
    def label(self) -> str:
        return _ALARM_LABELS[self.kind]

    @property
    def banner(self) -> str:
        """Prominent one-line text; empty when no banner should be shown."""

        if self.kind == ALARM_KIND_HIGH:
            return "心率过高 · 当前 %s BPM" % _format_bpm(self.hr_x10)
        if self.kind == ALARM_KIND_LOW:
            return "心率过低 · 当前 %s BPM" % _format_bpm(self.hr_x10)
        if self.kind == ALARM_KIND_INVALID:
            return "心率无效 · 未检测到心率"
        return ""


class HeartRateAlarmEvaluator:
    """Local mirror of the device alarm rule (3 updates + 5 BPM hysteresis)."""

    def __init__(
        self,
        low_bpm: int = ALARM_LOW_BPM,
        high_bpm: int = ALARM_HIGH_BPM,
        hysteresis_bpm: int = ALARM_HYSTERESIS_BPM,
        confirm_count: int = ALARM_CONFIRM_COUNT,
    ) -> None:
        if low_bpm <= 0 or high_bpm <= low_bpm:
            raise ValueError("alarm limits must satisfy 0 < low < high")
        if hysteresis_bpm < 0:
            raise ValueError("hysteresis_bpm must not be negative")
        if confirm_count < 1:
            raise ValueError("confirm_count must be at least 1")

        self.low_bpm = int(low_bpm)
        self.high_bpm = int(high_bpm)
        self.hysteresis_bpm = int(hysteresis_bpm)
        self.confirm_count = int(confirm_count)
        self._state = ALARM_KIND_NORMAL
        self._over_count = 0

    @property
    def state(self) -> str:
        return self._state

    def reset(self) -> None:
        self._state = ALARM_KIND_NORMAL
        self._over_count = 0

    def update(self, hr_x10: Optional[int]) -> str:
        """Feed one heart-rate sample and return the local alarm state."""

        if hr_x10 is None or hr_x10 == HR_INVALID:
            self._state = ALARM_KIND_NORMAL
            self._over_count = 0
            return self._state

        too_high = hr_x10 > self.high_bpm * 10
        too_low = hr_x10 < self.low_bpm * 10

        if self._state == ALARM_KIND_HIGH:
            # Clear only at or below high - hysteresis (e.g. 115 for 120).
            if hr_x10 <= (self.high_bpm - self.hysteresis_bpm) * 10:
                self._state = ALARM_KIND_NORMAL
                self._over_count = 0
        elif self._state == ALARM_KIND_LOW:
            # Clear only at or above low + hysteresis (e.g. 55 for 50).
            if hr_x10 >= (self.low_bpm + self.hysteresis_bpm) * 10:
                self._state = ALARM_KIND_NORMAL
                self._over_count = 0
        elif too_high or too_low:
            self._over_count += 1
            if self._over_count >= self.confirm_count:
                self._state = ALARM_KIND_HIGH if too_high else ALARM_KIND_LOW
        else:
            self._over_count = 0

        return self._state


class AlarmTracker:
    """Combine frame data into the alarm state shown by the GUI.

    ``device_alarm`` is the device's ``FrameFlags.HR_ALARM`` bit.  Pass
    ``True``/``False`` when the stream carries it (the current firmware does),
    or ``None`` to fall back to :class:`HeartRateAlarmEvaluator`.
    """

    def __init__(
        self,
        low_bpm: int = ALARM_LOW_BPM,
        high_bpm: int = ALARM_HIGH_BPM,
        hysteresis_bpm: int = ALARM_HYSTERESIS_BPM,
        confirm_count: int = ALARM_CONFIRM_COUNT,
    ) -> None:
        self.low_bpm = int(low_bpm)
        self.high_bpm = int(high_bpm)
        self.hysteresis_bpm = int(hysteresis_bpm)
        self._evaluator = HeartRateAlarmEvaluator(
            low_bpm=low_bpm,
            high_bpm=high_bpm,
            hysteresis_bpm=hysteresis_bpm,
            confirm_count=confirm_count,
        )
        self._status = AlarmStatus(ALARM_KIND_NONE, None)
        self._direction: Optional[str] = None

    @property
    def status(self) -> AlarmStatus:
        return self._status

    def reset(self) -> None:
        """Forget everything; used on disconnect and session reset."""

        self._evaluator.reset()
        self._status = AlarmStatus(ALARM_KIND_NONE, None)
        self._direction = None

    def update(
        self,
        hr_x10: Optional[int],
        device_alarm: Optional[bool] = None,
    ) -> AlarmStatus:
        if hr_x10 is None:
            self.reset()
            return self._status

        if hr_x10 == HR_INVALID:
            self._evaluator.reset()
            self._direction = None
            self._status = AlarmStatus(ALARM_KIND_INVALID, hr_x10)
            return self._status

        local_kind = self._evaluator.update(hr_x10)

        if device_alarm is None:
            kind = local_kind
        elif device_alarm:
            if hr_x10 > self.high_bpm * 10:
                kind = ALARM_KIND_HIGH
            elif hr_x10 < self.low_bpm * 10:
                kind = ALARM_KIND_LOW
            elif self._direction in (ALARM_KIND_HIGH, ALARM_KIND_LOW):
                # Device keeps the alarm through the 5 BPM hysteresis band.
                kind = self._direction
            elif local_kind in (ALARM_KIND_HIGH, ALARM_KIND_LOW):
                kind = local_kind
            else:
                # Joined mid-alarm with the rate already inside the band:
                # pick the nearer side so the prompt still names a direction.
                midpoint = (self.low_bpm + self.high_bpm) * 5
                kind = ALARM_KIND_HIGH if hr_x10 >= midpoint else ALARM_KIND_LOW
        else:
            kind = ALARM_KIND_NORMAL

        if kind in (ALARM_KIND_HIGH, ALARM_KIND_LOW):
            self._direction = kind
        else:
            self._direction = None
        self._status = AlarmStatus(kind, hr_x10)
        return self._status


__all__ = [
    "ALARM_CONFIRM_COUNT",
    "ALARM_HIGH_BPM",
    "ALARM_HYSTERESIS_BPM",
    "ALARM_KIND_HIGH",
    "ALARM_KIND_INVALID",
    "ALARM_KIND_LOW",
    "ALARM_KIND_NONE",
    "ALARM_KIND_NORMAL",
    "ALARM_LOW_BPM",
    "AlarmStatus",
    "AlarmTracker",
    "HeartRateAlarmEvaluator",
]
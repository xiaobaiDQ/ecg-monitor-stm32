"""Unit tests for the Qt-independent heart-rate alarm logic."""

import unittest

from pc_host.gui.alarm import (
    ALARM_KIND_HIGH,
    ALARM_KIND_INVALID,
    ALARM_KIND_LOW,
    ALARM_KIND_NONE,
    ALARM_KIND_NORMAL,
    AlarmStatus,
    AlarmTracker,
    HeartRateAlarmEvaluator,
)
from pc_host.protocol import HR_INVALID


class EvaluatorRuleTests(unittest.TestCase):
    """The local rule mirrors firmware/services/alarm.c."""

    def test_three_consecutive_high_updates_confirm_the_alarm(self):
        evaluator = HeartRateAlarmEvaluator()

        self.assertEqual(evaluator.update(1210), ALARM_KIND_NORMAL)
        self.assertEqual(evaluator.update(1300), ALARM_KIND_NORMAL)
        self.assertEqual(evaluator.update(1250), ALARM_KIND_HIGH)

    def test_three_consecutive_low_updates_confirm_the_alarm(self):
        evaluator = HeartRateAlarmEvaluator()
        for _ in range(2):
            self.assertEqual(evaluator.update(450), ALARM_KIND_NORMAL)
        self.assertEqual(evaluator.update(490), ALARM_KIND_LOW)

    def test_a_normal_sample_resets_the_confirmation_counter(self):
        evaluator = HeartRateAlarmEvaluator()
        evaluator.update(1300)
        evaluator.update(1300)
        evaluator.update(800)  # reset
        evaluator.update(1300)
        self.assertEqual(evaluator.update(1300), ALARM_KIND_NORMAL)
        self.assertEqual(evaluator.update(1300), ALARM_KIND_HIGH)

    def test_high_alarm_clears_only_below_high_minus_hysteresis(self):
        evaluator = HeartRateAlarmEvaluator()
        for _ in range(3):
            evaluator.update(1300)
        self.assertEqual(evaluator.state, ALARM_KIND_HIGH)

        self.assertEqual(evaluator.update(1160), ALARM_KIND_HIGH)
        self.assertEqual(evaluator.update(1150), ALARM_KIND_NORMAL)

    def test_low_alarm_clears_only_above_low_plus_hysteresis(self):
        evaluator = HeartRateAlarmEvaluator()
        for _ in range(3):
            evaluator.update(450)
        self.assertEqual(evaluator.state, ALARM_KIND_LOW)

        self.assertEqual(evaluator.update(540), ALARM_KIND_LOW)
        self.assertEqual(evaluator.update(550), ALARM_KIND_NORMAL)

    def test_limits_are_inclusive(self):
        evaluator = HeartRateAlarmEvaluator()
        for hr in (1200, 500, 1200, 500, 1200, 500):
            self.assertEqual(evaluator.update(hr), ALARM_KIND_NORMAL)

    def test_invalid_rate_resets_an_active_alarm(self):
        evaluator = HeartRateAlarmEvaluator()
        for _ in range(3):
            evaluator.update(1300)
        self.assertEqual(evaluator.state, ALARM_KIND_HIGH)

        self.assertEqual(evaluator.update(HR_INVALID), ALARM_KIND_NORMAL)
        self.assertEqual(evaluator.update(1300), ALARM_KIND_NORMAL)
        self.assertEqual(evaluator.update(1300), ALARM_KIND_NORMAL)
        self.assertEqual(evaluator.update(1300), ALARM_KIND_HIGH)

    def test_none_rate_is_treated_as_invalid(self):
        evaluator = HeartRateAlarmEvaluator()
        self.assertEqual(evaluator.update(None), ALARM_KIND_NORMAL)

    def test_reset_clears_state_and_counter(self):
        evaluator = HeartRateAlarmEvaluator()
        for _ in range(3):
            evaluator.update(1300)
        evaluator.reset()
        self.assertEqual(evaluator.state, ALARM_KIND_NORMAL)
        self.assertEqual(evaluator.update(1300), ALARM_KIND_NORMAL)


class TrackerDeviceSourceTests(unittest.TestCase):
    """The current firmware sends its alarm state in frame flags."""

    def test_device_normal_wins_over_a_high_local_reading(self):
        tracker = AlarmTracker()
        for _ in range(3):
            status = tracker.update(1300, device_alarm=False)
        self.assertEqual(status.kind, ALARM_KIND_NORMAL)
        self.assertFalse(status.active)

    def test_device_alarm_selects_high_or_low_from_the_rate(self):
        tracker = AlarmTracker()
        self.assertEqual(
            tracker.update(1310, device_alarm=True).kind, ALARM_KIND_HIGH
        )
        self.assertEqual(
            tracker.update(450, device_alarm=True).kind, ALARM_KIND_LOW
        )

    def test_device_alarm_keeps_direction_inside_the_hysteresis_band(self):
        tracker = AlarmTracker()
        tracker.update(1310, device_alarm=True)
        self.assertEqual(
            tracker.update(1180, device_alarm=True).kind, ALARM_KIND_HIGH
        )
        tracker.update(450, device_alarm=True)
        self.assertEqual(
            tracker.update(560, device_alarm=True).kind, ALARM_KIND_LOW
        )

    def test_device_clearing_the_alarm_returns_to_normal(self):
        tracker = AlarmTracker()
        tracker.update(1310, device_alarm=True)
        status = tracker.update(1140, device_alarm=False)
        self.assertEqual(status.kind, ALARM_KIND_NORMAL)
        self.assertFalse(status.active)

    def test_invalid_rate_never_reports_high_or_low(self):
        tracker = AlarmTracker()
        tracker.update(1310, device_alarm=True)
        status = tracker.update(HR_INVALID, device_alarm=True)
        self.assertEqual(status.kind, ALARM_KIND_INVALID)
        self.assertFalse(status.active)
        self.assertNotIn("过高", status.banner)
        self.assertNotIn("过低", status.banner)
        self.assertIn("心率无效", status.banner)

    def test_none_rate_is_no_data_not_an_alarm(self):
        tracker = AlarmTracker()
        tracker.update(1310, device_alarm=True)
        status = tracker.update(None, device_alarm=True)
        self.assertEqual(status.kind, ALARM_KIND_NONE)
        self.assertFalse(status.active)

    def test_reset_clears_an_active_alarm(self):
        tracker = AlarmTracker()
        tracker.update(1310, device_alarm=True)
        tracker.reset()
        self.assertEqual(tracker.status.kind, ALARM_KIND_NONE)
        self.assertFalse(tracker.status.active)


class TrackerLocalFallbackTests(unittest.TestCase):
    """Without a device alarm bit the local 3-update rule takes over."""

    def test_local_rule_confirms_after_three_updates(self):
        tracker = AlarmTracker()
        self.assertEqual(tracker.update(1300).kind, ALARM_KIND_NORMAL)
        self.assertEqual(tracker.update(1300).kind, ALARM_KIND_NORMAL)
        self.assertEqual(tracker.update(1300).kind, ALARM_KIND_HIGH)

    def test_local_hysteresis_clears_after_five_bpm(self):
        tracker = AlarmTracker()
        for _ in range(3):
            tracker.update(1300)
        self.assertEqual(tracker.update(1160).kind, ALARM_KIND_HIGH)
        self.assertEqual(tracker.update(1150).kind, ALARM_KIND_NORMAL)


class AlarmStatusTextTests(unittest.TestCase):
    def test_banners_name_the_direction_and_current_rate(self):
        high = AlarmStatus(ALARM_KIND_HIGH, 1320)
        low = AlarmStatus(ALARM_KIND_LOW, 440)
        self.assertEqual(high.banner, "心率过高 · 当前 132 BPM")
        self.assertEqual(low.banner, "心率过低 · 当前 44 BPM")
        self.assertEqual(high.label, "心率过高")
        self.assertEqual(low.label, "心率过低")

    def test_invalid_banner_does_not_claim_high_or_low(self):
        invalid = AlarmStatus(ALARM_KIND_INVALID, HR_INVALID)
        self.assertEqual(invalid.banner, "心率无效 · 未检测到心率")
        self.assertIsNone(invalid.hr_bpm)
        self.assertFalse(invalid.active)

    def test_normal_and_no_data_have_no_banner(self):
        self.assertEqual(AlarmStatus(ALARM_KIND_NORMAL, 720).banner, "")
        self.assertEqual(AlarmStatus(ALARM_KIND_NONE, None).banner, "")
        self.assertEqual(AlarmStatus(ALARM_KIND_NONE, None).label, "无数据")


if __name__ == "__main__":
    unittest.main()
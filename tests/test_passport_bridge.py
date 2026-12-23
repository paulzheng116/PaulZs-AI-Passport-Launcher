#!/usr/bin/env python3
"""Tests for the plan-quota part of tools/passport_bridge.py (GET /v1/quota)."""
import datetime as dt
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import passport_bridge as B  # noqa: E402

NOW = B.parse_ts("2026-12-23T16:13:00Z")


def iso(ts):
    return dt.datetime.fromtimestamp(ts, dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


class QuotaTest(unittest.TestCase):
    def test_session_and_weekly(self):
        win = B.quota_windows({"sessionRemainingPercent": 61, "sessionResetAt": iso(NOW + 47 * 60),
                               "weeklyRemainingPercent": 66.4, "weeklyResetAt": iso(NOW + 330000)}, NOW)
        self.assertEqual(win, [{"hours": 5, "left": 61, "reset_s": 2820},
                               {"hours": 168, "left": 66, "reset_s": 330000}, None])

    def test_missing_window_is_null_not_zero(self):
        win = B.quota_windows({"weeklyRemainingPercent": 0, "weeklyResetAt": iso(NOW + 60)}, NOW)
        self.assertIsNone(win[0])
        self.assertEqual(win[1]["left"], 0)

    def test_expired_percentage_is_dropped(self):
        win = B.quota_windows({"weeklyRemainingPercent": 99, "weeklyResetAt": iso(NOW - 1)}, NOW)
        self.assertEqual(win[1], {"hours": 168, "left": None, "reset_s": None})

    def test_long_window_counts_as_month(self):
        win = B.quota_windows({"weeklyRemainingPercent": 40, "weeklyWindowSeconds": 30 * 86400}, NOW)
        self.assertEqual(win, [None, None, {"hours": 720, "left": 40, "reset_s": None}])

    def test_payload_never_carries_account_data(self):
        with tempfile.TemporaryDirectory() as d:
            root = Path(d)
            snap = {"plan": "Max", "email": "someone@example.com", "accountID": "acct-secret", "org": "org-secret",
                    "savedAt": "2026-12-23T16:12:21Z", "weeklyRemainingPercent": 50}
            (root / "claude_snapshot.json").write_text(json.dumps(snap))
            (root / "cursor_snapshot.json").write_text("not json")
            payload = B.Usage([], None, {}, root).quota_payload()
        self.assertEqual([a["id"] for a in payload["agents"]], ["claude", "codex"])   # 坏快照不出现，也不报错
        claude, codex = payload["agents"]
        self.assertEqual((claude["plan"], claude["win"][1]["left"], claude["tok"]), ("Max", 50, [0, 0, 0]))
        self.assertEqual((codex["age_s"], codex["win"]), (None, [None, None, None]))
        text = json.dumps(payload)
        for secret in ("example.com", "acct-secret", "org-secret"):
            self.assertNotIn(secret, text)


if __name__ == "__main__":
    unittest.main()

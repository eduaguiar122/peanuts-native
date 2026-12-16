"""Synthetic dev16 intervals without device data."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
from tdk_audit import upload_intervals


class TemporalUploadTests(unittest.TestCase):
    def setUp(self):
        self.events = [("begin", {"sgsr":"0"})]
        for i in range(65):
            self.events.append(("frame", dict(step=str(i), gw_calls="2", gw_wide="1",
                                              gw_tiny="2", gw_bytes="512", gw_ns=str(1000000*i))))

    def test_control(self):
        v=upload_intervals(self.events, "motion")
        self.assertEqual(v["prepare_gw_ms"], dict(mean=32.5, p50=32, p95=61, maximum=64))
        self.assertEqual(v["totals"], dict(calls=128, wide=64, tiny=128, bytes=32768, both_min=64))
        self.events.append(("sgsr", {}))
        with self.assertRaises(ValueError):
            upload_intervals(self.events, "motion")

    def test_private(self):
        with self.assertRaises(ValueError):
            upload_intervals(self.events, "sgsr")
        self.events[0][1]["sgsr"]="1"
        self.assertEqual(upload_intervals(self.events, "sgsr")["intervals"], 64)
        self.events[-1][1]["gw_tiny"]="3"
        with self.assertRaises(ValueError):
            upload_intervals(self.events, "sgsr")
        with self.assertRaises(ValueError):
            upload_intervals(self.events[:-1], "sgsr")

    def test_overlap(self):
        for _,r in self.events[1:]:
            r["gw_both"]="1"
        v=upload_intervals(self.events, "motion")
        self.assertEqual(v["totals"], dict(calls=128, wide=64, tiny=128, both=64, bytes=32768))
        for both in ("2","-1"):
            self.events[-1][1]["gw_both"]=both
            with self.assertRaises(ValueError):
                upload_intervals(self.events, "motion")
        self.events[-1][1].update(gw_both="0")
        with self.assertRaises(ValueError):
            upload_intervals(self.events, "motion")


if __name__ == "__main__":
    unittest.main()

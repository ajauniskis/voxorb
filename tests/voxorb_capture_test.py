import struct
import unittest

from tools import voxorb_capture as capture


class CaptureTest(unittest.TestCase):
    def test_partial_pcm_frame_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "partial S16_LE frame"):
            capture.measure_pcm(b"\x00\x00\xff")

    def test_exact_zero_runs_keep_frame_boundaries(self):
        samples = [0] * 539 + [-32768] + [0] * 479 + [1] + [0] * 480
        pcm = struct.pack(f"<{len(samples)}h", *samples)
        self.assertEqual(capture.measure_pcm(pcm), (1500, 32768, [(0, 539), (1020, 1500)]))

    def test_mute_run_must_match_each_control(self):
        cues = [(6.0, "touch", "mute"), (12.0, "touch", "unmute"),
                (29.0, "host", "mute"), (35.0, "host", "unmute")]
        startup = [(0, 539)]
        touch = [(7 * capture.RATE, 13 * capture.RATE)]
        host = [(29 * capture.RATE + 539, 35 * capture.RATE + 539)]
        self.assertEqual(capture.check_mute_runs(startup + touch + host, cues), [])
        self.assertTrue(capture.check_mute_runs(startup + host, cues))
        late_host = [(30 * capture.RATE, 35 * capture.RATE)]
        self.assertTrue(capture.check_mute_runs(startup + touch + late_host, cues))

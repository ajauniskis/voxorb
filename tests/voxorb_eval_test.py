from pathlib import Path
import struct
import tempfile
import unittest
import wave

from tools import voxorb_eval as ev


def write_wav(path, channels, frames, rate=48000):
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(channels)
        wav.setsampwidth(2)
        wav.setframerate(rate)
        wav.writeframes(b"".join(struct.pack("<" + "h" * channels, *frame) for frame in frames))


class EvalTests(unittest.TestCase):
    def test_inspect_accepts_ordered_stereo_take(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "take.wav"
            write_wav(path, 2, [(100, -50), (200, -60), (300, -70)])
            info = ev.inspect_wav(path)
            self.assertEqual(info["channels"], 2)
            self.assertEqual(info["rate"], 48000)
            self.assertEqual(info["frames"], 3)
            self.assertEqual(info["slot0"][1], 200)
            self.assertEqual(info["slot1"][1], -60)

    def test_inspect_rejects_mono_or_wrong_rate(self):
        with tempfile.TemporaryDirectory() as directory:
            mono = Path(directory) / "mono.wav"
            write_wav(mono, 1, [(1,), (2,)])
            with self.assertRaisesRegex(ValueError, "two"):
                ev.inspect_wav(mono)
            slow = Path(directory) / "slow.wav"
            write_wav(slow, 2, [(1, 2)], rate=16000)
            with self.assertRaisesRegex(ValueError, "48000"):
                ev.inspect_wav(slow)

    def test_inspect_rejects_wrong_frame_count(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "short.wav"
            write_wav(path, 2, [(1, 2)] * 10)
            with self.assertRaisesRegex(ValueError, "frames"):
                ev.inspect_wav(path, seconds=1)

    def test_mono_reference_matches_firmware_average_and_saturation(self):
        frames = [(-32768, 32767), (1000, -500), (10000, 10000), (-10000, -10000), (-10, -5), (9, 15)]
        self.assertEqual(ev.mono_reference(frames), [0, 1000, 32767, -32768, -28, 48])

    def test_mapping_requires_six_db_separation(self):
        strong = ev.mapping_result(quiet=(10, 10), tone=(80, 20), intended=0)
        self.assertEqual(strong["status"], "mapped")
        self.assertGreaterEqual(strong["separation_db"], 6)
        weak = ev.mapping_result(quiet=(10, 10), tone=(40, 30), intended=0)
        self.assertEqual(weak["status"], "inconclusive")

    def test_score_counts_correct_words_against_reference(self):
        result = ev.score_transcript("the quick brown fox", "the quick red fox")
        self.assertEqual(result["correct"], 3)
        self.assertEqual(result["total"], 4)

    def test_level_match_equalizes_clip_rms(self):
        quiet = [1000] * 100
        loud = [4000] * 100
        matched = ev.level_match([quiet, loud])
        rms = [ev.rms(clip) for clip in matched]
        self.assertAlmostEqual(rms[0], rms[1], places=4)

    def test_downsample_48k_to_16k_keeps_slot_order(self):
        frames = [(30, 3), (60, 6), (90, 9), (12, 21), (15, 24), (18, 27)]
        self.assertEqual(ev.downsample_48k_to_16k(frames), [(60, 6), (15, 24)])

    def test_measure_reports_peak_and_clipped_samples(self):
        report = ev.measure_samples([0, 100, -32768, 32767, -50])
        self.assertEqual(report["peak"], 32768)
        self.assertEqual(report["clipped"], 2)
        self.assertEqual(report["frames"], 5)

    def test_record_rejects_duration_outside_replay_cap(self):
        with self.assertRaisesRegex(ValueError, "1 to 30"):
            ev.record("take.wav", 31, 2)

    def test_match_cli_writes_level_matched_mono_clips(self):
        with tempfile.TemporaryDirectory() as directory:
            quiet = Path(directory) / "quiet.wav"
            loud = Path(directory) / "loud.wav"
            write_wav(quiet, 1, [(1000,)] * 100)
            write_wav(loud, 1, [(4000,)] * 100)
            out = Path(directory) / "matched"
            self.assertEqual(ev.main(["match", str(out), str(quiet), str(loud)]), 0)
            first = ev.read_wav(out / "clip-01.wav")
            second = ev.read_wav(out / "clip-02.wav")
            self.assertAlmostEqual(ev.rms([frame[0] for frame in first["samples"]]),
                                   ev.rms([frame[0] for frame in second["samples"]]), places=4)

    def test_replay_rejects_takes_longer_than_thirty_seconds(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "long.wav"
            write_wav(path, 2, [(1, 2)] * (48000 * 30 + 1))
            with self.assertRaisesRegex(ValueError, "30"):
                ev.replay("/dev/null", path, "s0-ns", Path(directory) / "out.wav")

    def test_replay_accepts_ready_header_from_dev_firmware(self):
        class FakePort:
            def __init__(self):
                self.writes = []
                self.payload = b""
                self._reads = []

            def write(self, data):
                self.writes.append(data)
                if data.startswith(b"\0replay "):
                    token = data.split()[1]
                    self._reads.append(b"\0VOXORB1 " + token + b" READY\n")
                elif len(data) == 12:
                    pcm = struct.pack("<hhh", 10, 20, 30)
                    self._reads.append(b"PCM 6\n" + pcm)
                return len(data)

            def read_until(self, expected=b"\n", size=None):
                buf = self._reads.pop(0)
                if expected in buf:
                    index = buf.index(expected) + len(expected)
                    rest = buf[index:]
                    if rest:
                        self._reads.insert(0, rest)
                    return buf[:index]
                return buf

            def read(self, size):
                buf = self._reads.pop(0)
                return buf[:size]

            def flush(self):
                return None

            write_timeout = 60

            def close(self):
                return None

            def __enter__(self):
                return self

            def __exit__(self, *args):
                return None

        fake = FakePort()
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "take.wav"
            out = Path(directory) / "out.wav"
            write_wav(path, 2, [(1, 2), (3, 4), (5, 6)])
            original_open = ev.open_port if hasattr(ev, "open_port") else None
            import tools.voxorb_dev as dev
            real_open = dev.open_port
            dev.open_port = lambda *args, **kwargs: fake
            try:
                result = ev.replay("/dev/fake", path, "s0-ns", out)
            finally:
                dev.open_port = real_open
            self.assertEqual(result["frames"], 3)
            self.assertEqual(ev.read_wav(out)["rate"], 16000)
            self.assertIsNone(original_open)


if __name__ == "__main__":
    unittest.main()

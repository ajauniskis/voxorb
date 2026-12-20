import io
import struct
import unittest
from unittest.mock import patch
import zlib

from tools import voxorb_screen as screen


class Port:
    def __init__(self, response):
        response = response.replace(screen.FRAME_START, screen.FRAME_START + b"12345678 ", 1)
        self.input = io.BytesIO(response)
        self.written = b""

    def write(self, data):
        self.written += data

    def read(self, size):
        return self.input.read(size)

    def read_until(self, expected=b"\n", size=None):
        data = bytearray()
        while size is None or len(data) < size:
            byte = self.read(1)
            if not byte:
                break
            data += byte
            if data.endswith(expected):
                break
        return bytes(data)


class ScreenTest(unittest.TestCase):
    def setUp(self):
        token = patch("tools.voxorb_dev.secrets.token_hex", return_value="12345678")
        token.start()
        self.addCleanup(token.stop)

    def test_screenshot(self):
        pixels = b"\x00\xf8\xe0\x07\x1f\x00" + bytes(screen.SCREEN_BYTES - 6)
        port = Port(b"CDC log text\n" + screen.FRAME_START + screen.SCREEN_HEADER
                    + pixels + screen.SCREEN_END)
        png = screen.encode_png(screen.exchange(port, b"screen"))
        self.assertEqual(port.written, b"\0ui 12345678 screen\n")
        self.assertEqual(struct.unpack_from(">II", png, 16), (466, 466))
        idat_size, kind = struct.unpack_from(">I4s", png, 33)
        self.assertEqual(kind, b"IDAT")
        scanlines = zlib.decompress(png[41:41 + idat_size])
        self.assertEqual(scanlines[:10], b"\x00\xff\x00\x00\x00\xff\x00\x00\x00\xff")
        self.assertEqual(len(scanlines), (466 * 3 + 1) * 466)

    def test_tap(self):
        port = Port(screen.FRAME_START + b"OK\n")
        self.assertIsNone(screen.exchange(port, b"tap 233 233"))
        self.assertEqual(port.written, b"\0ui 12345678 tap 233 233\n")

    def test_power(self):
        port = Port(screen.FRAME_START + b"OK\n")
        self.assertIsNone(screen.exchange(port, b"power"))
        self.assertEqual(port.written, b"\0ui 12345678 power\n")

    def test_battery_status(self):
        for status in ("absent", "unavailable", "0 idle", "74 charging", "100 idle"):
            with self.subTest(status=status):
                port = Port(b"old log\n" + screen.FRAME_START + f"BATTERY {status}\n".encode())
                self.assertEqual(screen.exchange(port, b"battery"), status)
                self.assertEqual(port.written, b"\0ui 12345678 battery\n")

    def test_stale_reply_cannot_acknowledge_power(self):
        port = Port(b"")
        port.input = io.BytesIO(screen.FRAME_START + b"deadbeef OK\n"
                                + screen.FRAME_START + b"12345678 ERROR display unavailable\n")
        with self.assertRaisesRegex(ValueError, "display unavailable"):
            screen.exchange(port, b"power")

    def test_invalid_battery_status(self):
        for reply in (b"OK\n", b"BATTERY 101 idle\n", b"BATTERY 0 charging"):
            with self.subTest(reply=reply), self.assertRaisesRegex(ValueError, "battery reply"):
                screen.exchange(Port(screen.FRAME_START + reply), b"battery")

    def test_failed_frames(self):
        for response, error in (
            (b"CDC log text\n", "No reply"),
            (screen.FRAME_START + b"SCREEN 466 466 1\n", "Invalid"),
            (screen.FRAME_START + b"ERROR display unavailable\n", "display unavailable"),
            (screen.FRAME_START + screen.SCREEN_HEADER + b"\x00", "Incomplete"),
            (screen.FRAME_START + screen.SCREEN_HEADER + bytes(screen.SCREEN_BYTES), "Incomplete"),
        ):
            with self.subTest(error=error), self.assertRaisesRegex(ValueError, error):
                screen.exchange(Port(response), b"screen")


if __name__ == "__main__":
    unittest.main()

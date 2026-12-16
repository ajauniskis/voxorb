import contextlib
import io
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

from tools import voxorb_update


CLI = Path(__file__).resolve().parents[1] / "tools" / "voxorb_update.py"


def voxorb_app():
    image = bytearray(296)
    image[0] = 0xE9
    image[12] = 9
    image[23] = 1
    image[32:36] = b"\x32\x54\xcd\xab"
    image[48:53] = b"1.0.0"
    image[80:86] = b"voxorb"
    image[176:208] = b"n" * 32
    image[288:296] = b"VOXOTA01"
    return image


class VoxOrbUpdateTest(unittest.TestCase):
    def test_short_usb_write_does_not_read_a_reply(self):
        board = Mock()
        board.write.return_value = 3
        link = voxorb_update.UpdateLink(None, board)

        with self.assertRaisesRegex(voxorb_update.UpdateError, "Incomplete USB write"):
            link.request(voxorb_update.FINISH)
        board.read.assert_not_called()

    def test_invalid_usb_replies_are_rejected(self):
        command = voxorb_update.FINISH
        for reply, error in (
            (b"\x04\x00\x00", "Incomplete USB response"),
            (struct.pack("<BBH", voxorb_update.WRITE, 0, 0), "Unexpected USB response"),
            (struct.pack("<BBH", command, 0, 1), "Unexpected USB response"),
            (struct.pack("<BBH", command, 4, 0), "Image validation failed"),
        ):
            with self.subTest(reply=reply):
                board = Mock()
                board.write.return_value = 4
                board.read.return_value = reply
                with self.assertRaisesRegex(voxorb_update.UpdateError, error):
                    voxorb_update.UpdateLink(None, board).request(command)

    def test_upload_checks_size_and_downgrade_before_sending_image(self):
        board = SimpleNamespace(serial_number="A123")
        args = SimpleNamespace(serial="A123", allow_downgrade=False)
        for slot_size, message in ((3, "cannot fit"), (4, "requires --allow-downgrade")):
            with self.subTest(slot_size=slot_size):
                link = Mock()
                link.status.return_value = SimpleNamespace(
                    slot_size=slot_size, requires_signature=True, version="2.0.0",
                )
                with (patch.object(voxorb_update, "select_board", return_value=board),
                      patch.object(voxorb_update, "UpdateLink") as link_type):
                    link_type.return_value.__enter__.return_value = link
                    with self.assertRaisesRegex(voxorb_update.UpdateError, message):
                        voxorb_update.upload_app(None, args, b"data", "1.0.0", bytes(32))
                link.request.assert_not_called()

    def test_merged_boot_image_is_rejected_before_usb_access(self):
        image = bytearray(b"\xff" * 0x10200)
        image[0] = 0xE9
        image[0x8000:0x8002] = b"\xaa\x50"
        image[0x10000] = 0xE9
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "firmware.bin"
            path.write_bytes(image)
            result = subprocess.run(
                [sys.executable, str(CLI), "upload", str(path)],
                capture_output=True, text=True,
            )
        self.assertEqual(result.returncode, 1)
        self.assertIn("merged BOOT image", result.stderr)
        self.assertIn("standalone app", result.stderr)


    def test_single_slot_voxorb_app_requires_boot_migration(self):
        image = voxorb_app()
        image[288:296] = bytes(8)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "legacy.bin"
            path.write_bytes(image)
            result = subprocess.run(
                [sys.executable, str(CLI), "upload", str(path)],
                capture_output=True, text=True,
            )
        self.assertEqual(result.returncode, 1)
        self.assertIn("no compatible USB update support", result.stderr)

    def test_multiple_connected_voxorbs_require_a_serial_before_upload(self):
        image = voxorb_app()
        boards = [SimpleNamespace(serial_number=serial) for serial in ("A123", "B456")]
        core = SimpleNamespace(
            find=lambda **kwargs: boards, NoBackendError=ImportError, USBError=OSError,
        )
        usb = SimpleNamespace(core=core, util=SimpleNamespace())
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "app.bin"
            path.write_bytes(image)
            output = io.StringIO()
            with (patch.dict(sys.modules, {"usb": usb, "usb.core": core, "usb.util": usb.util}),
                  patch.object(sys, "argv", [str(CLI), "upload", str(path)]),
                  contextlib.redirect_stderr(output)):
                self.assertEqual(voxorb_update.main(), 1)
        self.assertIn("Select one using --serial", output.getvalue())
        self.assertIn("A123", output.getvalue())
        self.assertIn("B456", output.getvalue())


    def test_accepted_upload_reports_the_board_boot_result(self):
        class USBTimeout(OSError):
            pass

        class Board:
            serial_number = "A123"

            def __init__(self, status, activated, lose_ack=False):
                self.status = status
                self.activated = activated
                self.lose_ack = lose_ack
                self.response = None
                self.requests = []

            def get_active_configuration(self):
                class Interface(list):
                    bInterfaceClass = 0xFF
                    bInterfaceSubClass = 0x56
                    bInterfaceProtocol = 1
                    bInterfaceNumber = 4

                audio = SimpleNamespace(bInterfaceClass=1, bInterfaceSubClass=1, bInterfaceProtocol=0)
                updater = Interface(SimpleNamespace(bEndpointAddress=address, bmAttributes=2)
                                    for address in (4, 0x84))
                return [audio, updater]

            def read(self, endpoint, size, timeout):
                if self.response is None:
                    raise USBTimeout()
                response, self.response = self.response, None
                return response

            def write(self, endpoint, frame, timeout):
                command, reserved, length = struct.unpack_from("<BBH", frame)
                request = frame[4:]
                if endpoint != 4 or reserved != 0 or length != len(request):
                    raise AssertionError("Invalid USB request frame")
                self.requests.append((command, request))
                payload = self.status if command == 1 else b""
                self.response = struct.pack("<BBH", command, 0, len(payload)) + payload
                if command == 5:
                    self.activated()
                    if self.lose_ack:
                        self.response = None
                return len(frame)

        def status(slot, other_state, boot_id, app_version, app_sha, other_sha):
            return struct.pack("<5B3xII32s32s32s", 1, 0, slot, 2, other_state,
                               0x500000, boot_id, app_version, app_sha * 32, other_sha * 32)

        before = status(0, 0xFF, 1, b"0.9.0", b"o", b"-")
        before_undefined = bytearray(before)
        before_undefined[3] = voxorb_update.OTA_UNDEFINED
        before_with_aborted_slot = status(0, 4, 1, b"0.9.0", b"o", b"s")
        confirmed = status(1, 2, 2, b"1.0.0", b"n", b"o")
        rollback = status(0, 4, 2, b"0.9.0", b"o", b"n")
        pending_rollback = status(0, 1, 2, b"0.9.0", b"o", b"n")

        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "app.bin"
            image = bytes(voxorb_app()) + b"\x11" * 1024 + b"\x22" * 1024
            path.write_bytes(image)
            args = [str(CLI), "upload", str(path), "--serial", "A123"]
            for name, initial, after, lose_ack, exit_code, message in (
                    ("confirmed", before, confirmed, False, 0, "Boot confirmed"),
                    ("undefined", before_undefined, confirmed, False, 0, "Boot confirmed"),
                    ("aborted", before, rollback, False, 3, "rolled back"),
                    ("pending", before, pending_rollback, True, 3, "rolled back"),
                    ("stale", before_with_aborted_slot, rollback, True, 4, "could not be confirmed"),
                    ("missing", before, None, False, 4, "could not be confirmed")):
                with self.subTest(name=name):
                    output = io.StringIO()
                    claimed = []
                    boards = []

                    def activate():
                        self.assertIn("Image accepted", output.getvalue())
                        boards[:] = [Board(after, self.fail)] if after is not None else []

                    initial_board = Board(initial, activate, lose_ack)
                    boards.append(initial_board)
                    core = SimpleNamespace(find=lambda **kwargs: boards, NoBackendError=ImportError,
                                           USBError=OSError, USBTimeoutError=USBTimeout)
                    util = SimpleNamespace(claim_interface=lambda board, number: claimed.append(number),
                                           dispose_resources=lambda board: None)
                    usb = SimpleNamespace(core=core, util=util)
                    clock = iter((0, 0, 2))
                    with (patch.dict(sys.modules, {"usb": usb, "usb.core": core, "usb.util": util}),
                          patch.object(sys, "argv", args),
                          patch.object(voxorb_update, "RECONNECT_SECONDS", 1),
                          patch.object(voxorb_update.time, "monotonic", lambda: next(clock)),
                          patch.object(voxorb_update.time, "sleep"),
                          contextlib.redirect_stdout(output), contextlib.redirect_stderr(output)):
                        self.assertEqual(voxorb_update.main(), exit_code)
                    self.assertIn("Recording can have gaps", output.getvalue())
                    self.assertIn(message, output.getvalue())
                    self.assertEqual("Warning: the running firmware reports undefined OTA state" in output.getvalue(),
                                     name == "undefined")
                    self.assertTrue(claimed)
                    self.assertEqual(set(claimed), {4})
                    self.assertEqual(initial_board.requests, [
                        (1, b""), (2, struct.pack("<I", len(image))),
                        (3, image[:1024]), (3, image[1024:2048]), (3, image[2048:]),
                        (4, b""), (5, b""),
                    ])


if __name__ == "__main__":
    unittest.main()

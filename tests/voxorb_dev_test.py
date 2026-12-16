import io
import json
from types import SimpleNamespace
import unittest
from unittest.mock import patch

from tools import voxorb_restart, voxorb_state
from tools.voxorb_dev import DeviceError, FRAME_START

TOKEN = b"12345678"
REPLY_START = FRAME_START + TOKEN + b" "


class Port:
    def __init__(self, response):
        self.input = io.BytesIO(response)
        self.writes = []

    def __enter__(self):
        return self

    def __exit__(self, *_):
        pass

    def write(self, data):
        self.writes.append(data)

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


def state_frame(boot_id, marker=REPLY_START):
    payload = json.dumps({
        "schema_version": 1,
        "firmware": {"boot_id": boot_id, "version": "1.2.3"},
        "ui": {"active_screen": "settings"},
        "battery": {"present": False, "percent": None},
    }).encode()
    return marker + f"STATE {len(payload)}\n".encode() + payload


def board(device, serial):
    vid, pid = voxorb_restart.VOXORB_USB_ID
    return SimpleNamespace(device=device, serial_number=serial, vid=vid, pid=pid)


@patch("tools.voxorb_dev.secrets.token_hex", return_value=TOKEN.decode())
class StateTest(unittest.TestCase):
    def test_device_state(self, _):
        stale = state_frame(14, FRAME_START + b"00000000 ")
        port = Port(b"old log\n" + stale + state_frame(15))
        state = voxorb_state.read_state(port)
        self.assertEqual(port.writes, [b"\0state " + TOKEN + b"\n"])
        self.assertEqual(state["firmware"], {"boot_id": 15, "version": "1.2.3"})
        self.assertEqual(state["ui"]["active_screen"], "settings")
        self.assertIsNone(state["battery"]["percent"])

    def test_incomplete_state(self, _):
        with self.assertRaisesRegex(ValueError, "Incomplete VoxOrb state"):
            voxorb_state.read_state(Port(state_frame(15)[:-1]))


@patch("tools.voxorb_dev.secrets.token_hex", return_value=TOKEN.decode())
class RestartTest(unittest.TestCase):
    def test_confirms_changed_boot_on_same_serial_after_lost_ack(self, _):
        initial = Port(state_frame(15))
        stale = Port(state_frame(15))
        restarted = Port(state_frame(16))
        selected = board("/dev/ttyACM0", "VOXORB-A")
        other = board("/dev/ttyACM0", "VOXORB-B")
        returned = board("/dev/ttyACM1", "VOXORB-A")
        ports = iter([[selected], [selected], [other], [other, returned]])
        connections = iter([initial, stale, restarted])
        opened = []

        def connect(device, timeout):
            opened.append(device)
            return next(connections)

        with patch.object(voxorb_restart.time, "sleep"), \
                patch.object(voxorb_restart.time, "monotonic", return_value=0):
            result = voxorb_restart.restart_device(selected.device, connect, lambda: next(ports))
        self.assertEqual(result, ("VOXORB-A", "1.2.3", 15, 16))
        self.assertEqual(opened, [selected.device, selected.device, returned.device])
        state_request = b"\0state " + TOKEN + b"\n"
        self.assertEqual(initial.writes, [state_request, b"\0restart " + TOKEN + b"\n"])
        self.assertEqual(stale.writes, [state_request])
        self.assertEqual(restarted.writes, [state_request])

    def test_reports_explicit_rejection(self, _):
        port = Port(state_frame(15) + REPLY_START + b"ERROR firmware update in progress\n")
        selected = board("/dev/ttyACM0", "VOXORB-A")
        with self.assertRaisesRegex(DeviceError, "firmware update in progress"):
            voxorb_restart.restart_device(selected.device, lambda *args, **kwargs: port, lambda: [selected])
        self.assertEqual(port.writes, [b"\0state " + TOKEN + b"\n", b"\0restart " + TOKEN + b"\n"])


if __name__ == "__main__":
    unittest.main()

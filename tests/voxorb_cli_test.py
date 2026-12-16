from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import voxorb_cli as cli


class CliTests(unittest.TestCase):
    def test_build_rejects_stale_generated_config(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            config = root / "build-dev/config/sdkconfig.json"
            config.parent.mkdir(parents=True)
            config.write_text('{"VOXORB_USB_CDC_LOG": true}')
            with patch.object(cli, "ROOT", root), patch.object(cli.subprocess, "call", return_value=0):
                with self.assertRaisesRegex(ValueError, "BOOTLOADER_APP_ROLLBACK_ENABLE"):
                    cli.build(["dev"])

    def test_auto_selects_unique_port(self):
        with patch.object(cli, "device_ports", return_value=["/dev/ttyACM0"]), \
                patch.object(cli, "run_tool", return_value=0) as run:
            self.assertEqual(cli.main(["state"]), 0)
            run.assert_called_once_with("state", ["--port", "/dev/ttyACM0"])

    def test_requires_selection_when_ambiguous(self):
        with patch.object(cli, "device_ports", return_value=["a", "b"]):
            with self.assertRaises(ValueError):
                cli.resolve_port(None)
            self.assertEqual(cli.resolve_port("b"), "b")

    def test_capture_forwards_mode_and_override(self):
        with patch.object(cli, "run_tool", return_value=0) as run:
            cli.main(["capture", "candidate", "--port", "b", "--baseline-report", "base.json"])
            run.assert_called_once_with("capture", ["candidate", "--baseline-report", "base.json", "--port", "b"])

    def test_update_does_not_require_cdc(self):
        with patch.object(cli, "run_tool", return_value=0) as run:
            cli.main(["update", "list"])
            run.assert_called_once_with("update", ["list"])


if __name__ == "__main__":
    unittest.main()

import json
from pathlib import Path
import tempfile
import unittest

from tools.build_config import check_build_config


class BuildConfigTest(unittest.TestCase):
    def check(self, config, target):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "sdkconfig.json"
            path.write_text(json.dumps(config))
            check_build_config(path, target)

    def test_dev_requires_rollback_and_cdc(self):
        config = {"BOOTLOADER_APP_ROLLBACK_ENABLE": True, "VOXORB_USB_CDC_LOG": True}
        self.check(config, "dev")
        for key in config:
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, key):
                self.check({**config, key: False}, "dev")
        with self.assertRaisesRegex(ValueError, "SECURE_SIGNED_ON_UPDATE"):
            self.check({**config, "SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT": True}, "dev")

    def test_release_requires_signed_updates_and_rollback(self):
        config = {"BOOTLOADER_APP_ROLLBACK_ENABLE": True, "SECURE_SIGNED_APPS_NO_SECURE_BOOT": True,
                  "SECURE_SIGNED_APPS_RSA_SCHEME": True, "SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT": True}
        self.check(config, "release")
        for key in config:
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, key):
                self.check({**config, key: False}, "release")
        for key in ("SECURE_BOOT", "SECURE_FLASH_ENC_ENABLED", "BOOTLOADER_APP_ANTI_ROLLBACK",
                    "SECURE_BOOT_BUILD_SIGNED_BINARIES", "VOXORB_USB_CDC_LOG"):
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, key):
                self.check({**config, key: True}, "release")


if __name__ == "__main__":
    unittest.main()

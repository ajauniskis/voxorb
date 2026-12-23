import unittest

from tools.voxorb_qemu import check_startup


HEALTHY_LOG = """\
rst:0x1 (POWERON),boot:0x4 (SPI_FLASH_BOOT)
I (234) main_task: Calling app_main()
I (234) voxorb: Firmware baseline ready
E (244) usbd_uac: USB Device Stack Init Fail
E (244) voxorb: USB microphone initialization failed
I (244) main_task: Returned from app_main()
qemu-system-xtensa: terminating on signal 15 from pid 15738 (timeout)
""".splitlines()

# Excerpt from a QEMU run that aborted in settings_store_init() and rebooted.
BOOT_LOOP_LOG = """\
rst:0x1 (POWERON),boot:0x4 (SPI_FLASH_BOOT)
I (203) main_task: Calling app_main()
I (203) voxorb: Firmware baseline ready
abort() was called at PC 0x4200be8e on core 0
Rebooting...
rst:0xc (RTC_SW_CPU_RST),boot:0x4 (SPI_FLASH_BOOT)
I (617) main_task: Calling app_main()
I (617) voxorb: Firmware baseline ready
abort() was called at PC 0x4200be8e on core 0
Rebooting...
qemu-system-xtensa: terminating on signal 15 from pid 26129 (timeout)
""".splitlines()


class QemuStartupCheckTest(unittest.TestCase):
    def test_healthy_qemu_log_passes(self):
        self.assertIn("Firmware baseline ready", check_startup(HEALTHY_LOG, 124))

    def test_boot_loop_log_fails(self):
        with self.assertRaisesRegex(ValueError, "expected one firmware startup"):
            check_startup(BOOT_LOOP_LOG, 124)

    def test_panic_without_repeat_fails(self):
        lines = [
            "rst:0x1 (POWERON),boot:0x4 (SPI_FLASH_BOOT)",
            "I (234) voxorb: Firmware baseline ready",
            "Guru Meditation Error: Core 0 panic'ed (LoadProhibited)",
        ]
        with self.assertRaisesRegex(ValueError, "Guru Meditation"):
            check_startup(lines, 124)

    def test_timeout_or_missing_marker_fails(self):
        with self.assertRaisesRegex(ValueError, "did not stay running"):
            check_startup(HEALTHY_LOG, 0)
        with self.assertRaisesRegex(ValueError, "expected one firmware startup"):
            check_startup(["rst:0x1 (POWERON),boot:0x4 (SPI_FLASH_BOOT)"], 124)


if __name__ == "__main__":
    unittest.main()

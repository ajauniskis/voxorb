"""Validate generated ESP-IDF configuration before accepting a VoxOrb build."""

import json
from pathlib import Path


def check_build_config(path: Path, target: str) -> None:
    config = json.loads(path.read_text())
    required = ["BOOTLOADER_APP_ROLLBACK_ENABLE"]
    disabled = ["SECURE_BOOT", "SECURE_FLASH_ENC_ENABLED", "BOOTLOADER_APP_ANTI_ROLLBACK",
                "SECURE_BOOT_BUILD_SIGNED_BINARIES"]
    if target == "release":
        required += ["SECURE_SIGNED_APPS_NO_SECURE_BOOT", "SECURE_SIGNED_APPS_RSA_SCHEME",
                     "SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT"]
        disabled += ["VOXORB_USB_CDC_LOG"]
    elif target == "dev":
        required += ["VOXORB_USB_CDC_LOG"]
        disabled += ["SECURE_SIGNED_APPS_NO_SECURE_BOOT", "SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT"]
    else:
        raise ValueError(f"Unknown build target: {target}")
    wrong = [f"{key}=y required" for key in required if not config.get(key)]
    wrong += [f"{key} must be disabled" for key in disabled if config.get(key)]
    if wrong:
        raise ValueError(f"Invalid {target} config ({', '.join(wrong)}). "
                         "Regenerate the SDK configuration from sdkconfig.defaults.")

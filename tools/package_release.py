#!/usr/bin/env python3
"""Build and package a VoxOrb release from the pinned ESP-IDF environment."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"


def package(version, key_path, idf_path):
    from cryptography.hazmat.primitives.asymmetric.rsa import RSAPrivateKey
    from cryptography.hazmat.primitives.serialization import load_pem_private_key

    try:
        key = load_pem_private_key(key_path.read_bytes(), password=None)
    except (TypeError, ValueError) as error:
        raise ValueError("Could not load the RSA-3072 private PEM key") from error
    if not isinstance(key, RSAPrivateKey) or key.key_size != 3072:
        raise ValueError("The signing key must be an RSA-3072 private PEM key")

    python = sys.executable
    subprocess.run([python, idf_path / "tools/idf.py", "-D", f"PROJECT_VER={version}",
                    "-D", f"SDKCONFIG={BUILD / 'sdkconfig.release'}", "build"], cwd=ROOT, check=True)
    config = json.loads((BUILD / "config/sdkconfig.json").read_text())
    if (not config.get("SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT")
            or not config.get("SECURE_SIGNED_APPS_RSA_SCHEME")
            or not config.get("BOOTLOADER_APP_ROLLBACK_ENABLE")
            or any(config.get(option) for option in (
                "SECURE_BOOT", "SECURE_FLASH_ENC_ENABLED", "BOOTLOADER_APP_ANTI_ROLLBACK",
                "SECURE_BOOT_BUILD_SIGNED_BINARIES", "VOXORB_USB_CDC_LOG",
            ))):
        raise ValueError("Release config is invalid. Regenerate build/sdkconfig.release from sdkconfig.defaults")

    manifest = json.loads((BUILD / "flasher_args.json").read_text())
    flash_files = {int(offset, 0): BUILD / filename
                   for offset, filename in manifest["flash_files"].items()}
    flash_size = config["ESPTOOLPY_FLASHSIZE"]
    table = BUILD / manifest["partition-table"]["file"]
    partition_tools = idf_path / "components/partition_table"
    subprocess.run([python, partition_tools / "gen_esp32part.py", "--flash-size", flash_size, table],
                   stdout=subprocess.DEVNULL, check=True)
    parttool = [python, partition_tools / "parttool.py", "--quiet", "--partition-table-file", table]
    partitions = {}
    for kind, subtype in [("data", "ota"), ("app", "ota_0"), ("app", "ota_1")]:
        result = subprocess.check_output(parttool + ["get_partition_info", "--partition-type", kind,
                                                    "--partition-subtype", subtype], text=True)
        partitions[subtype] = tuple(int(value, 0) for value in result.split())
    ota_offset, ota_size = partitions["ota"]
    first_slot, _ = partitions["ota_0"]
    app = manifest["app"]
    if int(app["offset"], 0) != first_slot:
        raise ValueError("The BOOT image must install its app in ota_0")
    empty_ota = b"\xFF" * ota_size
    if flash_files[ota_offset].read_bytes() != empty_ota:
        raise ValueError("The BOOT image needs erased OTA metadata")

    with tempfile.TemporaryDirectory(dir=BUILD) as staging:
        signed = Path(staging) / f"voxorb-{version}-app.bin"
        merged = Path(staging) / f"voxorb-{version}-boot.bin"
        subprocess.run([python, "-m", "espsecure", "sign_data", "--version", "2", "--keyfile", key_path,
                        "--output", signed, BUILD / app["file"]], check=True)
        signed_bytes = signed.read_bytes()
        for slot in ("ota_0", "ota_1"):
            _, slot_size = partitions[slot]
            if len(signed_bytes) > slot_size:
                raise ValueError(f"Signed app is {len(signed_bytes)} bytes, but {slot} fits {slot_size} bytes")
            print(f"Signed app fits {slot} ({len(signed_bytes)} of {slot_size} bytes)", flush=True)
        flash_files[first_slot] = signed
        command = [python, "-m", "esptool", "--chip", "esp32s3", "merge_bin", "--output", merged]
        command.extend(manifest["write_flash_args"])
        for offset, path in flash_files.items():
            command.extend([hex(offset), path])
        subprocess.run(command, check=True)
        boot_bytes = merged.read_bytes()
        if (boot_bytes[first_slot:first_slot + len(signed_bytes)] != signed_bytes
                or boot_bytes[ota_offset:ota_offset + ota_size] != empty_ota):
            raise ValueError("Merged image verification failed")
        for artifact in (signed, merged):
            print(artifact.replace(BUILD / artifact.name))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version", help="Stable release version, for example 0.2.0")
    parser.add_argument("signing_key", type=Path, help="RSA-3072 private PEM key outside the checkout")
    args = parser.parse_args()
    if not re.fullmatch(r"(0|[1-9][0-9]*)(\.(0|[1-9][0-9]*)){2}", args.version) or len(args.version) > 31:
        parser.error("version must be a stable MAJOR.MINOR.PATCH tag of at most 31 characters")
    key_path = args.signing_key.resolve()
    if not key_path.is_file() or key_path.is_relative_to(ROOT):
        parser.error("provide an existing private key file outside this checkout")
    if not os.environ.get("IDF_PATH"):
        parser.error("activate the pinned ESP-IDF environment first")
    try:
        package(args.version, key_path, Path(os.environ["IDF_PATH"]))
    except (OSError, KeyError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Packaging failed: {error}\n")


if __name__ == "__main__":
    main()

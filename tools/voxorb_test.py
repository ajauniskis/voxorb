"""Compile and run the native host tests, then run the Python suite."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
C_TESTS = {
    "audio_capture": ["main/audio_capture.c", "main/voice.c", "main/usb/mic_volume.c"],
    "settings": ["main/settings.c"],
    "settings_store": ["main/settings_store.c"],
    "screen_policy": ["main/screen_policy.c"],
    "battery_gauge": ["main/battery_gauge.c"],
    "usb_upload": ["main/usb/usb_upload.c", "main/usb/usb_update_receive.c"],
    "usb_host": ["main/usb/usb_host.c", "main/mute_policy.c", "main/audio_capture.c", "main/voice.c"],
}


def test_generated_uac(directory):
    components = ROOT / "managed_components"
    uac = components / "espressif__usb_device_uac"
    tinyusb_audio = components / "espressif__tinyusb/src/class/audio/audio_device.c"
    if not uac.exists() or not tinyusb_audio.exists():
        print("Skipping generated UAC test. Run voxorb qemu to prepare firmware dependencies.")
        return

    # Compile the actual patched code with host shims for the USB transfer and clock.
    source = (uac / "usb_device_uac.c").read_text()
    handlers = source[source.index('#include "mic_volume.h"'):
                      source.index("bool tud_audio_set_itf_close_EP_cb")]
    descriptor_dir = uac / "tusb_uac"
    descriptors = (descriptor_dir / "uac_descriptors.h").read_text()
    mic_desc = descriptors.split("#define TUD_AUDIO_MIC_DESCRIPTOR(", 1)[1]
    feature = re.search(r"(?m)^    TUD_AUDIO_DESC_FEATURE_UNIT_N_CHANNEL.*", mic_desc)
    if feature is None:
        raise ValueError("Missing microphone feature-unit descriptor")
    feature_line = feature.group()
    (directory / "generated_uac.h").write_text(
        '#include "uac_descriptors.h"\n'
        "#define AUDIO_CTRL_RW 3\n#define AUDIO_CTRL_NONE 0\n"
        "#define AUDIO_FEATURE_UNIT_CTRL_MUTE_POS 0\n"
        "#define AUDIO_FEATURE_UNIT_CTRL_VOLUME_POS 2\n"
        "#define TUSB_DESC_CS_INTERFACE 0x24\n#define AUDIO_CS_AC_INTERFACE_FEATURE_UNIT 6\n"
        "#define U32_TO_U8S_LE(n) ((n) & 255), (((n) >> 8) & 255), "
        "(((n) >> 16) & 255), (((n) >> 24) & 255)\n"
        + "\nstatic const uint8_t feature_descriptor[] = {\n" + feature_line.rstrip("\\")
        + "\n};\n" + handlers
    )
    audio_driver = tinyusb_audio.read_text()
    seed_start = audio_driver.index("    const uint16_t voxorb_feature_unit")
    seed_end = audio_driver.index("    TU_VERIFY(tud_control_xfer", seed_start)
    (directory / "generated_uac_out.h").write_text(audio_driver[seed_start:seed_end])

    for channels in (1, 2):
        print(f"Running generated UAC test ({channels} channels)", flush=True)
        binary = directory / f"uac-{channels}"
        subprocess.run(
            ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-pthread",
             "-I", "tests/host", "-I", "main", "-I", "main/usb", "-I", str(directory),
             "-I", str(descriptor_dir), "-DCONFIG_UAC_SPEAKER_CHANNEL_NUM=0",
             f"-DCONFIG_UAC_MIC_CHANNEL_NUM={channels}",
             f"-DCONFIG_VOXORB_DIAGNOSTIC_STEREO={channels - 1}",
             *C_TESTS["audio_capture"], "tests/uac_feature_test.c", "-o", str(binary)],
            cwd=ROOT, check=True,
        )
        subprocess.run([binary], check=True)


def main():
    try:
        with tempfile.TemporaryDirectory(prefix="voxorb-host-tests-") as directory:
            (Path(directory) / "sdkconfig.h").write_text("")
            for name, sources in C_TESTS.items():
                variants = [(name, [])]
                if name in ("settings", "settings_store"):
                    variants.append((f"{name}-diag", ["-DCONFIG_VOXORB_DIAGNOSTIC_STEREO=1"]))
                for variant, flags in variants:
                    print(f"Running C test {variant}", flush=True)
                    binary = Path(directory) / variant
                    subprocess.run(
                        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-pthread",
                         "-I", "tests/host", "-I", "main", "-I", "main/usb", "-I", directory,
                         *flags, *sources, f"tests/{name}_test.c", "-o", str(binary)],
                        cwd=ROOT, check=True,
                    )
                    subprocess.run([binary], check=True)
            test_generated_uac(Path(directory))

        subprocess.run(
            [sys.executable, "-B", "-m", "unittest", "discover", "-s", "tests", "-p", "*_test.py"],
            cwd=ROOT, check=True,
        )
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"voxorb test: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

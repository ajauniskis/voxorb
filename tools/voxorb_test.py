"""Compile and run the native host tests, then run the Python suite."""

from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
C_TESTS = {
    "audio_capture": ["main/audio_capture.c", "main/voice.c", "main/usb/mic_volume.c"],
    "settings": ["main/settings.c"],
    "screen_policy": ["main/screen_policy.c"],
    "usb_upload": ["main/usb/usb_upload.c", "main/usb/usb_update_receive.c"],
    "usb_host": ["main/usb/usb_host.c", "main/audio_capture.c", "main/voice.c"],
}


def main():
    try:
        with tempfile.TemporaryDirectory(prefix="voxorb-host-tests-") as directory:
            for name, sources in C_TESTS.items():
                print(f"Running C test {name}", flush=True)
                binary = Path(directory) / name
                subprocess.run(
                    ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                     "-I", "tests/host", "-I", "main", "-I", "main/usb",
                     *sources, f"tests/{name}_test.c", "-o", str(binary)],
                    cwd=ROOT, check=True,
                )
                subprocess.run([binary], check=True)

        subprocess.run(
            [sys.executable, "-B", "-m", "unittest", "discover", "-s", "tests", "-p", "*_test.py"],
            cwd=ROOT, check=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        print(f"voxorb test: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

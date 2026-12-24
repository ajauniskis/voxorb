"""Project-local command line for VoxOrb development."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from serial.tools import list_ports
from tools.build_config import check_build_config

ROOT = Path(__file__).resolve().parent
USB_ID = (0x303A, 0x564F)
COMMANDS = {
    "ports": "List connected VoxOrb CDC ports",
    "state": "Read device state as JSON",
    "restart": "Restart the device and confirm the new boot",
    "screen": "Capture a screen or send a tap, power, or battery command",
    "capture": "Measure microphone capture against a baseline",
    "stream": "Check microphone stream start, stop, and reopen on a dev board",
    "test": "Run the native C and Python host tests",
    "qemu": "Build and smoke-test firmware startup in QEMU",
    "update": "List USB updaters or upload an app image",
    "build": "Build development, diagnostic, or release firmware, or package a signed release",
    "eval": "Record, derive, replay, and score the raw-audio evaluation corpus",
}


def device_ports():
    return sorted(p.device for p in list_ports.comports() if (p.vid, p.pid) == USB_ID)


def resolve_port(port):
    if port:
        return port
    ports = device_ports()
    if not ports:
        raise ValueError("No VoxOrb CDC port visible. Check USB connection and host device access "
                         "(sandboxed commands may need host access).")
    if len(ports) != 1:
        raise ValueError(f"Found {len(ports)} VoxOrb CDC ports. Use --port to select one.")
    return ports[0]


def run_tool(name, args):
    return subprocess.call([sys.executable, str(ROOT / "tools" / f"voxorb_{name}.py"), *args])


def tool_help(name):
    result = subprocess.run(
        [sys.executable, str(ROOT / "tools" / f"voxorb_{name}.py"), "--help"],
        text=True, capture_output=True, check=False)
    if result.returncode:
        sys.stderr.write(result.stderr)
        return result.returncode
    help_text = result.stdout.replace(f"voxorb_{name}.py", f"voxorb {name}")
    if name != "update":
        help_text = help_text.replace("--port PORT", "[--port PORT]", 1)
        help_text = help_text.replace("VoxOrb CDC device, e.g. /dev/ttyACM0", "Override automatic CDC port detection")
        help_text = help_text.replace("VoxOrb dev CDC device", "Override automatic CDC port detection")
    if name == "screen":
        help_text = help_text.replace("{screen,battery,power,tap}", "{capture,battery,power,tap}")
    print(help_text, end="")
    return 0


IDF_SHELL = """
set -e
idf_python="$(uv python find --managed-python 3.13.18)"
export PATH="$(dirname "$idf_python"):$PATH"
source "$HOME/esp/esp-idf-v5.5.6/export.sh" >/dev/null
idf.py --version | grep -Fx 'ESP-IDF v5.5.6' >&2
exec "$@"
"""


def run_idf(command):
    with tempfile.TemporaryDirectory(prefix="voxorb-uv-") as cache:
        env = os.environ.copy()
        env.setdefault("UV_CACHE_DIR", cache)
        return subprocess.call(["bash", "-c", IDF_SHELL, "voxorb-idf", *command], cwd=ROOT, env=env)


def build(args):
    parser = argparse.ArgumentParser(prog="voxorb build", description=COMMANDS["build"])
    commands = parser.add_subparsers(dest="target", required=True)
    commands.add_parser("dev", help="Build development firmware with CDC logs")
    commands.add_parser("diag", help="Build development firmware with raw stereo USB capture")
    commands.add_parser("release", help="Build the shipped firmware configuration")
    package = commands.add_parser("package", help="Build and sign release artifacts")
    package.add_argument("version", help="Stable version, e.g. 0.2.0")
    package.add_argument("--signing-key", required=True, help="Path to RSA-3072 private PEM outside the checkout")
    options = parser.parse_args(args)
    if options.target == "dev":
        command = ["idf.py", "-B", "build-dev", "-D", "SDKCONFIG=sdkconfig.dev",
                   "-D", "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.dev.defaults", "build"]
    elif options.target == "diag":
        command = ["idf.py", "-B", "build-diag", "-D", "SDKCONFIG=sdkconfig.diag",
                   "-D", "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.dev.defaults;sdkconfig.diag.defaults",
                   "build"]
    elif options.target == "release":
        command = ["idf.py", "build"]
    else:
        command = ["python", "tools/package_release.py", options.version, str(Path(options.signing_key).resolve())]
    result = run_idf(command)
    if result == 0 and options.target != "package":
        directory = {"dev": "build-dev", "diag": "build-diag"}.get(options.target, "build")
        check_build_config(ROOT / directory / "config/sdkconfig.json", options.target)
    return result


def qemu(args):
    parser = argparse.ArgumentParser(prog="voxorb qemu", description=COMMANDS["qemu"])
    parser.add_argument("--release-image", type=Path, help="Smoke-test an already packaged merged BOOT image")
    options = parser.parse_args(args)
    if options.release_image:
        return run_idf(["python", "tools/voxorb_qemu.py", str(options.release_image.resolve())])
    result = build(["dev"])
    if result:
        return result
    return run_idf(["python", "tools/voxorb_qemu.py"])


def main(argv=None):
    args = list(sys.argv[1:] if argv is None else argv)
    parser = argparse.ArgumentParser(
        prog="voxorb", description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="Use 'voxorb COMMAND --help' for command options. Device commands auto-detect the port; override with --port.")
    parser.add_argument("command", choices=COMMANDS,
                        help=argparse.SUPPRESS)
    parser.description += "\n\nCommands:\n" + "\n".join(f"  {k:8} {v}" for k, v in COMMANDS.items())
    if not args or args[0] in ("-h", "--help"):
        parser.print_help()
        return 0
    command = parser.parse_args(args[:1]).command
    rest = args[1:]
    try:
        if command == "ports":
            argparse.ArgumentParser(prog="voxorb ports", description=COMMANDS[command]).parse_args(rest)
            for port in device_ports():
                print(port)
            return 0
        if command == "build":
            return build(rest)
        if command == "qemu":
            return qemu(rest)
        if command == "test":
            argparse.ArgumentParser(prog="voxorb test", description=COMMANDS[command]).parse_args(rest)
            return run_tool(command, [])
        if command == "update":
            if rest in (["--help"], ["-h"]):
                return tool_help(command)
            return run_tool(command, rest)
        if command == "eval":
            if rest in (["--help"], ["-h"]) or not rest:
                return tool_help(command) if rest else run_tool(command, ["--help"])
            if rest[0] in ("record", "replay"):
                port_parser = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
                port_parser.add_argument("--port")
                options, remaining = port_parser.parse_known_args(rest)
                return run_tool(command, [*remaining, "--port", resolve_port(options.port)])
            return run_tool(command, rest)
        # Consume the optional port here and pass the remaining arguments to the tool.
        port_parser = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
        port_parser.add_argument("--port")
        options, remaining = port_parser.parse_known_args(rest)
        if "--help" in remaining or "-h" in remaining:
            return tool_help(command)
        port = resolve_port(options.port)
        if command == "screen" and remaining and remaining[0] == "capture":
            remaining[0] = "screen"
        if command == "capture":
            return run_tool(command, [*remaining, "--port", port])
        return run_tool(command, ["--port", port, *remaining])
    except (OSError, ValueError) as error:
        parser.exit(1, f"voxorb: {error}\n")


if __name__ == "__main__":
    sys.exit(main())

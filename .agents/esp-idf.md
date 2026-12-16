# Activate ESP-IDF

Use Bash. Run activation and the ESP-IDF or pyserial command in the same shell.

```bash
idf_python="$(uv python find --managed-python 3.13.18)"
export PATH="$(dirname "$idf_python"):$PATH"
source "$HOME/esp/esp-idf-v5.5.6/export.sh"
idf.py --version
```

Confirm the version is v5.5.6. If uv's cache is read-only, run `export UV_CACHE_DIR="$(mktemp -d)"` and retry activation.

## Install on Omarchy

Run this on hosts that lack the pinned toolchain.

```bash
sudo pacman -S --needed git cmake ninja flex bison pkgconf libusb uv
uv python install --no-bin 3.13.18
idf_python="$(uv python find --managed-python 3.13.18)"
export PATH="$(dirname "$idf_python"):$PATH"
mkdir -p "$HOME/esp"
git clone --branch v5.5.6 --recurse-submodules \
  https://github.com/espressif/esp-idf.git "$HOME/esp/esp-idf-v5.5.6"
"$HOME/esp/esp-idf-v5.5.6/install.sh" esp32s3
```

Resume at activation after installation.

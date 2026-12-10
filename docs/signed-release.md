# Signed release artifacts

Build releases from the tagged source with the [pinned ESP-IDF environment](development.md#build-from-a-clean-checkout-on-omarchy-linux). The release firmware uses ESP-IDF app signature verification on USB updates. It trusts the RSA-3072 signer of the running image. Hardware Secure Boot and eFuse provisioning stay disabled, so BOOT can install a different signing lineage or an unsigned dev build.

## Signing key

For the first OTA-capable release, generate one key outside the checkout. Use the same key for subsequent releases and keep a private backup. A future release workflow can use this key from the GitHub Actions release environment secret.

```bash
umask 077
mkdir -p "$HOME/.local/share/voxorb/signing"
export VOXORB_SIGNING_KEY="$HOME/.local/share/voxorb/signing/release.pem"
python -m espsecure generate_signing_key --version 2 --scheme rsa3072 "$VOXORB_SIGNING_KEY"
```

For later releases, set `VOXORB_SIGNING_KEY` to the existing key. Dev builds use the dev configuration and can be built and updated without the release key.

## Package the release

From the repo root, set `version` to the exact release tag. The packager builds the release firmware with that version and signs the app once. It checks the signed app against both slots and verifies the merged contents against the standalone app and erased OTA metadata before writing the final files.

```bash
version=0.2.0
python tools/package_release.py "$version" "$VOXORB_SIGNING_KEY"
sha256sum "build/voxorb-$version-app.bin" "build/voxorb-$version-boot.bin"
```

| Artifact | Use |
| --- | --- |
| `voxorb-<version>-app.bin` | Signed app for the Linux USB uploader |
| `voxorb-<version>-boot.bin` | Merged image for initial installation, single-slot migration, and recovery at flash address `0x0` |

The merged image contains the bootloader, partition table, erased OTA selection data, and the same signed app at the `ota_0` address. Attach both files and their SHA-256 checksums to the GitHub release. Link the [Linux installation and recovery instructions](../INSTALL.md) from the release notes.

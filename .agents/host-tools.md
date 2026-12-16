# Run VoxOrb tools

From the repository root, use `uv run --locked voxorb --help` for the project-local CLI. After `uv sync --locked`, you can activate `.venv` and run `voxorb` directly.

```bash
uv run --locked voxorb ports
uv run --locked voxorb state
uv run --locked voxorb restart
uv run --locked voxorb screen capture screen.png
uv run --locked voxorb screen tap 120 80
uv run --locked voxorb capture baseline > baseline.json
uv run --locked voxorb capture candidate --baseline-report baseline.json > candidate.json
uv run --locked voxorb update list
uv run --locked voxorb build dev
uv run --locked voxorb build release
uv run --locked voxorb build package "$version" --signing-key "$VOXORB_SIGNING_KEY"
```

Device commands auto-detect a single VoxOrb CDC port. Use `--port DEVICE` to select one when multiple ports are present. USB updates use `--serial` on the upload command. Close serial monitors before using device commands.

Build commands activate the pinned [ESP-IDF environment](esp-idf.md). Release packaging requires a signing key outside the checkout. In a sandbox with a read-only uv cache, set `UV_CACHE_DIR` to a writable temporary directory. For USB commands in a sandbox without host device visibility, request host access through the command tool's supported permission mechanism.

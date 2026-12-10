---
name: release
description: Preview and publish a VoxOrb GitHub release after version confirmation.
---

# Release VoxOrb
Run this workflow only when the maintainer explicitly invokes `$release`.

## Review the release

1. Confirm `origin` points to `ajauniskis/voxorb`. Fetch `origin/main` and tags, then pin the full SHA of the fetched main tip. Base the release on that commit, regardless of the current checkout. If SSH access to the private repo fails, fetch via HTTPS with the GitHub CLI credential helper for that command:

   ```bash
   git -c credential.helper= -c 'credential.helper=!gh auth git-credential' \
     fetch --tags https://github.com/ajauniskis/voxorb.git main
   ```

   For the HTTPS fetch, pin `FETCH_HEAD`.
2. Use `gh release list --repo ajauniskis/voxorb` to find the highest published stable SemVer whose tag is an ancestor of the target. Published stable means a non-draft, non-prerelease release with a `MAJOR.MINOR.PATCH` tag. If stable releases exist but none is on this history, resolve the baseline with the maintainer. With no stable releases, review the target's full history and propose an initial version using the documented roadmap. An initial release has no bump.
3. Review the commits and diff from the previous release tag to the target. Read linked PRs and issues when the impact or validation is unclear. If the range is empty, report it and stop. Recommend the highest applicable bump based on shipped behavior:
   - **Major** for incompatible changes to supported behavior, such as a removed USB audio format or board target. While on `0.x`, explain the break and suggest the next minor unless the release is intended to establish `1.0.0`.
   - **Minor** for compatible features, such as a new supported recording mode.
   - **Patch** for compatible fixes and small corrections. Explain when the reviewed changes give little reason to ship a release.

## Build the release artifacts

Use the [signed release build and packaging commands](../../../docs/development.md#signed-release-artifacts) at the pinned commit. Use the same maintainer-held signing key as the previous OTA-capable release. Keep the key outside the checkout. If the key is unavailable, stop before proposing publication.

Set `boot_image` and `app_image` to the generated `voxorb-<version>-boot.bin` and `voxorb-<version>-app.bin` paths. Record both SHA-256 checksums. Confirm that the merged image contains that exact signed app and resets OTA selection. Keep the two tested files for publication after approval.

## Draft and confirm

Generate the changelog draft with [the VoxOrb git-cliff config](../../../.github/cliff.toml). From the repo root, set `sha` to the reviewed commit and `previous_tag` to the stable baseline, or leave `previous_tag` unset for the first release. Write the output to a temporary file.

```bash
changelog_file=$(mktemp)
uvx --from git-cliff==2.14.2 git-cliff --offline --config .github/cliff.toml \
  --strip all --output "$changelog_file" "${previous_tag:+$previous_tag..}$sha"
```

If the default uv directories are read-only, set `UV_CACHE_DIR` and `UV_TOOL_DIR` to writable temporary paths for the command.

Review the generated groups against the diff. Move user-facing changes with plain commit titles out of **Other Changes** into the relevant section, deduplicate related entries, and preserve the PR links.

Use `MAJOR.MINOR.PATCH — <main change>` as the title. Start the body with an original paragraph in plain language. Tell users what changed, who benefits, and why it matters. One or two sentences usually cover a patch. A larger release can earn another paragraph.

Follow the opener with applicable sections in this order: **Breaking Changes**, **Features**, **Improvements**, and **Fixes**. Explain upgrade steps under breaking changes. Write one bullet per user-visible outcome and link the relevant PR in the bullet. Put noteworthy internal work in a collapsed **Other Changes** section. Omit empty sections. Include a short **Compatibility and Validation** section when board support, USB host behavior, or test limits matter. Cite checks for the candidate and distinguish QEMU startup from physical USB audio testing. End with a GitHub `previous...new` compare link when there is a previous release.

Add an **Install and update** section with both exact asset names and SHA-256 checksums. Link to `INSTALL.md` at the pinned commit. Identify the merged BOOT image for initial installation, migration, and recovery, and the standalone signed app for routine USB updates.

Use the bare version as the Git tag (for example, `0.1.0`). Post the complete proposed release title and notes in the chat, along with the exact tag, bump rationale, and target SHA. Ask whether to publish this version with these notes or make changes. Wait for explicit approval to publish. If the maintainer requests changes to the notes or version, apply them and post the complete revised preview for approval.

## Publish and verify

1. Recheck the remote main tip, release baseline, and tag availability after approval. If the tip or baseline changed, refresh the preview and ask for approval again. If the proposed tag or release already exists, report the collision and stop.
2. Save the approved body to a temporary Markdown file and publish the exact commit via GitHub CLI:

   ```bash
   gh release create "$tag" "$boot_image" "$app_image" --repo ajauniskis/voxorb --target "$sha" \
     --title "$title" --notes-file "$notes_file"
   ```

3. Use `gh release view` and the remote tag to verify the published title, body, commit, asset names, and SHA-256 digests against the approved preview. Return the release URL. If creation returns an uncertain result, check the remote release and tag before retrying. Leave existing releases and tags in place if verification fails and report what needs resolution.

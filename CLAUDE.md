# SMZ3 Universe: rules for agents

## Releases

Never release a version without asking the owner (Doctor Utsugi) first, every time. Pushing a `v*` tag makes CI publish a
GitHub release for every platform, and the owner decides when that happens. Committing and pushing to `main` is fine;
tagging, creating a GitHub release and bumping the version for a release need the owner's yes for that specific release.

CI has no Apple silicon runner, so a release also needs `SMZ3-macos-arm64.tar.gz` (the site and the arm64 build's
updater ask for it). `tools/release-mac-arm64.sh <tag>` builds it on a Mac over SSH (`SMZ3_MAC_HOST`) and uploads it
with its `.sha256`. The owner's machine runs it by itself for the latest release when that file is missing; after a
release, check that it is there.

Every step of a release (notes, tag, Apple silicon build, server, smz3.com Changelog and Downloads, browser version,
checks) is in `docs/RELEASING.md`.

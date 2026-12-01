# Releasing a version

Only with the owner's yes for that version (CLAUDE.md). The steps, in order:

1. Release notes. Copy what `docs/release-notes/unreleased.md` lists into `docs/release-notes/<tag>.md` (the tag
   with its `v`, for example `v0.17.1.md`), grouped under `###` headings, and start `unreleased.md` again with its first
   line naming the new tag. CI puts that file at the top of the GitHub release, and the site's Changelog shows it.
2. Tag. Commit and push to `main`, then `git tag -a <tag> -m "SMZ3 Universe <tag>"` and push the tag. CI
   (`.github/workflows/pc.yml`) builds every platform and publishes the GitHub release. `tools/prepare_assets.py` stops
   the build if the map tables are missing or short.
3. macOS on Apple silicon. CI cannot build it: `tools/release-mac-arm64.sh <tag>` builds
   `SMZ3-macos-arm64.tar.gz` on a Mac and uploads it with its `.sha256`. Check the release has it.
4. Server. If anything under `core/gen`, `core/smgen`, `core/z3gen` or `server/ladder/smz3daily*.c` changed since
   the last release, rebuild `smz3daily` (also installed as `smz3draft`) from the tag with
   `server/ladder/build-daily.sh` on the server, and check it gives the same daily and Draft seeds as the old one for
   a few windows before installing it. If the proof rules changed, rebuild `smz3check` with
   `server/ladder/build-check.sh` the same way. Restart the `smz3` service: `/api/version` then reports the new tag at
   once (it asks GitHub at most every 15 minutes otherwise).
5. smz3.com. Add the new version at the top of Recent releases in `frontends/site/index.html` (link, date, one line on
   what changed). `frontends/site/deploy.sh` (with `SMZ3_SITE_HOST`) puts the site up and writes `changelog.json` from
   every tagged version's notes, so the Changelog page gets the new version. Downloads relabel themselves: the page
   reads the tag from `/api/version` and points each button at that release's file, hiding a button whose file the
   release does not have.
6. Browser version. `frontends/web/build.sh` from the tag, then `tools/web-deploy.sh` (with `SMZ3_WEB_HOST`).
7. Check. On smz3.com: Downloads shows the new version and every button links a file of that release (the Apple
   silicon one once step 3 is done); `/changelog` shows the new version first; `/play/` reports the new version. On a
   device, the in-app update offers the new version.

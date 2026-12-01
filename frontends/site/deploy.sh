#!/usr/bin/env bash
# Puts the smz3.com landing page (this folder) on the server, where Caddy serves it from /srv/smz3-site (server/deploy/Caddyfile).
#   SMZ3_SITE_HOST=user@server frontends/site/deploy.sh
# The files go to a staging folder over there first and are installed only once all of them arrived, so a broken copy
# leaves the live page as it was. Caddy compresses on the fly (encode), so nothing is precompressed here.
set -euo pipefail
SRC="$(cd "$(dirname "$0")" && pwd)"
HOST="${SMZ3_SITE_HOST:?set SMZ3_SITE_HOST to the server (user@host)}"
SITE=/srv/smz3-site
FILES=(index.html site.css site.js logo.png favicon.png bg.webp)
for f in "${FILES[@]}"; do [ -f "$SRC/$f" ] || { echo "missing $SRC/$f" >&2; exit 1; }; done
ls "$SRC"/icons/*.png >/dev/null || { echo "missing $SRC/icons (tools/gen_site_icons.py)" >&2; exit 1; }
STAGE="$(mktemp -d)"
trap 'rm -r "$STAGE"' EXIT
for f in "${FILES[@]}"; do cp "$SRC/$f" "$STAGE/"; done
mkdir "$STAGE/icons" && cp "$SRC"/icons/*.png "$STAGE/icons/"
mkdir "$STAGE/about" && cp "$SRC"/about/*.webp "$STAGE/about/"
# The changelog page's data: each tagged version's docs/release-notes/<tag>.md with the tag's date, newest first.
python3 -I - "$SRC/../../docs/release-notes" "$STAGE/changelog.json" "$(git -C "$SRC" for-each-ref --format='%(refname:short) %(creatordate:short)' 'refs/tags/v*')" <<'PY'
import json, re, sys
from pathlib import Path
notes, out, tags = Path(sys.argv[1]), Path(sys.argv[2]), dict(l.split() for l in sys.argv[3].splitlines() if l.strip())
key = lambda v: tuple(int(n) for n in re.findall(r"\d+", v))
versions = sorted((v for v in tags if (notes / (v + ".md")).is_file()), key=key, reverse=True)
out.write_text(json.dumps([{"version": v, "date": tags[v], "notes": (notes / (v + ".md")).read_text()} for v in versions]))
print(len(versions), "versions in changelog.json")
PY
# Every asset URL gets ?v=<its content hash> (site.css and site.js after their own URLs are versioned), so a changed file is fetched at once while the rest stay cached (Caddyfile).
python3 -I - "$STAGE" <<'PY'
import hashlib, re, sys
from pathlib import Path
st = Path(sys.argv[1])
h = lambda *ps: hashlib.sha256(b"".join(p.read_bytes() for p in ps)).hexdigest()[:10]
css = st / "site.css"
css.write_text(css.read_text().replace("url(/bg.webp)", f"url(/bg.webp?v={h(st / 'bg.webp')})"))
js = st / "site.js"
q = h(*sorted((st / "icons").glob("*.png")), st / "logo.png")
js.write_text(js.read_text().replace("const IMG_Q = '';", f"const IMG_Q = '?v={q}';", 1))
idx = st / "index.html"
idx.write_text(re.sub(r'((?:src|href)="/((?:site\.css|site\.js|favicon\.png|logo\.png|(?:icons/[\w-]+\.png|about/[\w-]+\.webp))))"',
                      lambda m: f'{m.group(1)}?v={h(st / m.group(2))}"', idx.read_text()))
PY
rsync -a --delete "$STAGE"/ "$HOST:smz3-site.new/"
ssh "$HOST" "sudo install -d -m 0755 -o root -g root $SITE $SITE/icons $SITE/about && sudo install -m 0644 -o root -g root ~/smz3-site.new/*.* $SITE/ &&
    sudo install -m 0644 -o root -g root ~/smz3-site.new/icons/* $SITE/icons/ &&
    sudo install -m 0644 -o root -g root ~/smz3-site.new/about/* $SITE/about/ && rm -r ~/smz3-site.new"
echo "deployed to $HOST:$SITE"

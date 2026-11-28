#!/usr/bin/env python3
"""The site icons SMZ3 Cas' Sprites has no picture of (A Link to the Past bosses and enemies, Super Metroid enemies), cut from
the ROMs you pass the same way the apps cut their world goal icons (core/gen/smz3_goalicons.c), into frontends/site/icons.

usage: gen_site_rom_icons.py <Super Metroid (JU) rom> <ALttP (JP 1.0) rom>

Only the PNGs land in the repository; the ROMs are read from the paths given and nothing of them is kept anywhere else."""
import os, subprocess, sys, tempfile
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "frontends/site/icons"
KEYS = {   # the cutter's name -> the site's icon key (site.js)
    "boss_armos": "armos", "boss_moldorm": "moldorm", "boss_helmasaur": "helmasaur", "boss_mothula": "mothula",
    "boss_blind": "blind", "boss_trinexx": "trinexx", "boss_lanmola": "lanmola", "zelda_hinox": "hinox", "zelda_keese": "keese", "zelda_rope": "rope",
    "metroid_pirate": "pirate", "metroid_zoomer": "zoomer", "metroid_sidehopper": "sidehopper",
}


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, "cut")
        subprocess.run(["cc", "-O2", "-w", "-I", str(ROOT / "core/gen"), "-o", exe, str(ROOT / "tools/gen_site_rom_icons.c"),
                        str(ROOT / "core/gen/smz3_dungeonmaps.c")], check=True)
        subprocess.run([exe, sys.argv[1], sys.argv[2], tmp], check=True)
        for name, key in KEYS.items():
            d = Path(tmp, name + ".pv").read_bytes()
            Image.frombytes("RGBA", (d[0], d[1]), d[2:2 + d[0] * d[1] * 4]).save(OUT / f"{key}.png", optimize=True)
    print(len(KEYS), "icons in", OUT)


if __name__ == "__main__":
    main()

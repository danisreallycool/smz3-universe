#!/usr/bin/env python3
"""Icons for the smz3.com site (frontends/site/icons), from SMZ3 Cas' Sprites (vendor/SMZ3CasSprites), the set the apps
already ship: item icons, the dungeon marks for A Link to the Past bosses it has no picture of, the Link sprites that draw
Link, a boss or an enemy (their preview, trimmed), and the Metroid from the Samus set. Nothing comes from a ROM. Run after vendor/SMZ3CasSprites is checked out;
site.js names the icons by these keys."""
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "vendor/SMZ3CasSprites/Sprites"
OUT = ROOT / "frontends/site/icons"

ITEMS = {
    "kraid": "kraid", "phantoon": "phantoon", "draygon": "draygon", "ridley": "ridley", "sporespawn": "spore spawn",
    "crocomire": "crocomire", "botwoon": "botwoon", "motherbrain": "mother brain", "goldentorizo": "bomb torizo",
    "hammer": "hammer", "glove": "gloves", "mitt": "gloves (2)", "sword": "sword", "master-sword": "sword (2)",
    "lamp": "lamp", "bow": "bow", "hookshot": "hookshot", "fire-rod": "fire rod", "ice-rod": "ice rod",
    "boots": "pegasus boots", "flippers": "zora's flippers", "moon-pearl": "moon pearl", "cape": "magic cape",
    "mirror": "magic mirror", "flute": "flute", "bombos": "bombos", "ether": "ether", "quake": "quake",
    "book": "book of mudora", "somaria": "cane of somaria", "byrna": "cane of byrna",
    "bottle": "bottle", "mushroom": "mushroom", "powder": "magic powder", "shovel": "shovel", "net": "bug catching net",
    "half-magic": "half magic", "heart": "heart container", "rupee": "twenty rupees",
    "missile": "missile", "super-missile": "super missile", "power-bomb": "power bomb", "energy-tank": "energy tank",
    "reserve-tank": "reserve tank", "morph-ball": "morphing ball", "morph-bombs": "morph bombs",
    "charge-beam": "charge beam", "ice-beam": "ice beam", "wave-beam": "wave beam", "spazer": "spazer",
    "plasma-beam": "plasma beam", "grapple": "grappling beam", "xray": "x-ray scope", "varia": "varia suit",
    "gravity": "gravity suit", "hijump": "hi-jump boots", "speed-booster": "speed booster", "space-jump": "space jump",
    "screw-attack": "screw attack", "spring-ball": "spring ball",
    "chest": "chest", "compass": "compass", "map": "map", "portal": "other game item", "daily": "important other game item",
}
DUNGEONS = {
    "agahnim": "agahnim", "armos": "eastern palace", "lanmola": "desert palace", "moldorm": "tower of hera",
    "helmasaur": "palace of darkness", "mothula": "skull woods", "blind": "thieves' town", "trinexx": "turtle rock",
}
LINK = {
    "ganon": "ganon.2", "kholdstare": "kholdstare.2", "arrghus": "arrghus.3", "vitreous": "vitreous.1",
    "link": "default", "moblin": "moblin.2", "octorok": "octorok.1", "stalfos": "stalfos.1", "lynel": "lynel-botw.1", "soldier": "soldiersprite.1",
}

SAMUS = {"metroid": "metroid"}


def save(img, key):
    img = img.convert("RGBA")
    box = img.getbbox()
    (img.crop(box) if box else img).save(OUT / f"{key}.png", optimize=True)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for key, name in ITEMS.items():
        save(Image.open(SRC / "Items" / f"{name}.png"), key)
    for key, name in DUNGEONS.items():
        save(Image.open(SRC / "Dungeons" / f"{name}.png"), key)
    for key, name in LINK.items():   # the preview's first frame, facing the viewer
        save(Image.open(SRC / "Link" / f"{name}.png").crop((0, 0, 64, 96)), key)
    for key, name in SAMUS.items():
        save(Image.open(SRC / "Samus" / f"{name}.png"), key)
    print(len(ITEMS) + len(DUNGEONS) + len(LINK) + len(SAMUS), "icons in", OUT)


if __name__ == "__main__":
    main()

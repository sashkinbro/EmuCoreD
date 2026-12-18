#!/usr/bin/env python3
"""Maps GameCube/Wii disc IDs to catalog cover entries.

The disc ID (for example GGSEA4) is read from the disc header at runtime, so a
renamed or shortened file still finds its cover. Dolphin's own per-game
settings files carry "# <ID> - <title>" headers; titles are matched against the
already published cover index only, so no artwork or index entry is invented.

Run from the project root:  python tools/build_disc_serials.py
Writes tools/assets/disc_serials_{gamecube,wii}.json, which export_cover_indexes.py
merges into the bundled lookup metadata (--apply updates the bundled files directly),
and prints the unmatched titles.
"""
import json
import re
import sys
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INI = ROOT / "coreGameCube/dolphin/Data/Sys/GameSettings"
COVERS = ROOT / "app/src/main/assets/catalog/covers"
OUT = ROOT / "tools/assets"
ALIASES = ROOT / "tools/assets/disc_title_aliases.json"
# First character of the ID: GameCube discs start with G/D/P/U, everything else is Wii.
GAMECUBE_PREFIX = set("GDPU")
FILLER = re.compile(r"\b(the|a|an|and|game|video|nintendo|edition|version)\b")
ROMAN = {"ii": "2", "iii": "3", "iv": "4", "vi": "6", "vii": "7", "viii": "8", "ix": "9"}


def norm(value):
    value = value.replace("+", " plus ")
    value = re.sub("[™®©]", "", value).lower().replace("ß", "ss").replace("ς", "σ")
    value = "".join(c for c in unicodedata.normalize("NFKD", value) if not unicodedata.category(c).startswith("M"))
    return re.sub(r"[\W_]+", " ", value).strip()


def tokens(normalized):
    text = FILLER.sub(" ", normalized)
    text = re.sub(r"\b(viii|vii|vi|iv|iii|ii|ix)\b", lambda m: ROMAN[m.group(0)], text)
    return tuple(sorted(text.split()))


def name_variants(name):
    """The raw name first, then the name without console/region/disc decorations."""
    stripped = re.sub(r"\s*[\[(][^\])]*[\])]", " ", name)
    stripped = re.sub(r"(?i)\b(gamecube|gc|wii|pal|ntsc|export|disc|disk)\s*\d?\s*$", " ", stripped)
    seen = []
    for value in (name, stripped):
        value = re.sub(r"\s+", " ", value).strip()
        if value and value not in seen:
            seen.append(value)
    return seen


def pick(ids, games):
    """Several catalog entries share a title (retail game plus fan mods): take the one
    with retail release data, else the oldest entry."""
    released = [i for i in ids if games[i].get("release_regions")]
    pool = released or list(ids)
    return str(min(pool, key=int))


def resolve(name, titles, candidates, by_tokens, games):
    normalized = norm(name)
    ids = candidates.get(normalized)
    if ids:
        return pick(ids, games)
    if normalized in titles:
        return titles[normalized]
    hits = by_tokens.get(tokens(normalized), set())
    return pick(hits, games) if len(hits) == 1 else None


def headers():
    for path in sorted(INI.glob("*.ini")):
        first = path.read_text(encoding="utf8", errors="ignore").splitlines()[:1]
        match = re.match(r"#\s*([A-Z0-9, ]+?)\s+-\s+(.+)$", first[0].strip()) if first else None
        if match:
            yield [i for i in re.split(r"[,\s]+", match.group(1)) if i], match.group(2).strip()


def main():
    aliases = json.loads(ALIASES.read_text(encoding="utf8")) if ALIASES.exists() else {}
    result, unmatched = {}, []
    for key in ("gamecube", "wii"):
        index = json.loads((COVERS / f"{key}.json").read_text(encoding="utf8"))
        titles, candidates, games = index["titles"], index["title_candidates"], index["games"]
        by_tokens = {}
        for gid, game in games.items():
            by_tokens.setdefault(tokens(norm(game["name"])), set()).add(gid)
        table, report = {}, []
        for ids, name in headers():
            ids = [i for i in ids if (i[0] in GAMECUBE_PREFIX) == (key == "gamecube")]
            if not ids:
                continue
            found = None
            for variant in name_variants(aliases.get(name, name)):
                found = resolve(variant, titles, candidates, by_tokens, games)
                if found is not None:
                    break
            if found is None:
                unmatched.append((key, ids, name))
                continue
            for i in ids:
                table[i] = str(found)
        # A 3-letter game code is shared by every region of a title; keep it only when unambiguous.
        family = {}
        for i, gid in table.items():
            family.setdefault(i[:3], set()).add(gid)
        for code, gids in family.items():
            if len(gids) == 1 and code not in table:
                table[code] = next(iter(gids))
        result[key] = dict(sorted(table.items()))
        print(key, "ids", len(table), "games covered", len(set(table.values())), "of", len(games))
    OUT.mkdir(parents=True, exist_ok=True)
    for key, table in result.items():
        (OUT / f"disc_serials_{key}.json").write_text(
            json.dumps(table, ensure_ascii=False, indent=0, separators=(",", ":")) + "\n", encoding="utf8")
    if "--apply" in sys.argv:
        # Update the bundled lookup metadata in place, byte-compatible with export_cover_indexes.py.
        for key, table in result.items():
            target = COVERS / f"{key}.json"
            index = json.loads(target.read_text(encoding="utf8"))
            index["serials"] = table
            target.write_bytes(json.dumps(index, ensure_ascii=False, separators=(",", ":")).encode("utf8"))
    print("unmatched titles:", len(unmatched))
    for key, ids, name in unmatched:
        print(f"  {key}\t{ids[0]}\t{name}")


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf8")
    main()

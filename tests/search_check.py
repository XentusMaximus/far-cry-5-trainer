"""Compares the list of the search with the pages of the menu: every card and row has to be in it, and the
other way round. Run it from anywhere: python tests/search_check.py"""
import pathlib
import re
import sys

menu = pathlib.Path(__file__).resolve().parent.parent / "src" / "menu"
pages = (menu / "menu.cpp").read_text(encoding="utf-8")
table = (menu / "search.cpp").read_text(encoding="utf-8")
text = r'"((?:[^"\\]|\\.)*)"'
listed = re.findall(r"^    \{%s, %s, (?:nullptr|%s), (?:nullptr|%s), (?:nullptr|%s)\}" % ((text,) * 5), table, re.M)

clean = lambda name: name.split("##")[0]
cards = {clean(c) for c in re.findall(r'(?:BeginCard|GroupCard)\([^"\n]*' + text, pages)}
rows = {clean(r) for r in re.findall(r"\b(?:ui::(?:Switch|Slider|Color|Choice|Button)|choice|KeyRow)\([^\"\n]*?" + text, pages)} | {"Hotkey", "Spawn", "Reset the theme"} | {clean(p) for p in re.findall(text, re.search(r"kPartNames\[kParts\] = \{(.*?)\}", (menu / "custom.cpp").read_text(encoding="utf-8")).group(1))}
rows |= set(re.findall(text, re.search(r"kNames\[entities::kHudParts\] = \{(.*?)\}", pages).group(1)))
# Not features: what only tells something, and small buttons that belong to another row.
skipped = {"STATUS", "NOT READY", "NOW", "PREVIEW", "WHICH FILES WORK", "Enabled", "Recolor", "Cancel", "Stop", "Try", "Forget these shaders", "Clear",
           "Undo / redo", "Play", "Remove", "Despawn", "Teleport", "Start over", "Load", "X", "Turn on third person", "Use these switches for all groups",
           "Sure?", "Spawn again", ""}

wrong = [f"not in the search: {n}" for n in sorted((cards | rows) - {name for line in listed for name in line} - skipped)]
wrong += [f"not in the menu: {p} > {c} > {r}" for p, c, r, _, u in listed if c not in cards or (r and r not in rows) or (u and u not in rows)]
wrong += [f"no page: {p}" for p in sorted({line[0] for line in listed}) if f'"{p}", ui::k' not in pages]
print("\n".join(wrong) or f"all ok, {len(listed)} entries")
sys.exit(bool(wrong))

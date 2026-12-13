#!/usr/bin/env python3
"""Builds text_toggles.json, the text the mod's plugin gives the game, from the KF4 re-translation workbook.

    python build_text.py [--proposed] [--text-json] [WORKBOOK.ods]

With no argument it reads the .ods workbook in this folder (KF4_retranslation.ods first). It takes the
Mod EN column of the Messages sheet (by Id) and of the Names sheet (items by Record; spells by Record),
wraps each message at its Wrap at width the way the game needs (the game breaks lines only where the text
says, except in the menus that word-wrap item and spell descriptions themselves), and writes text_toggles.json
next to this script: every message and name the four toggles (Translation, Character Names, Item and Spell
Names, Enemies and Terms) change, for each mix of them, with the US Fixed column as the text when all are off.
With --text-json it also writes text.json, the old single version with everything on, for Holyland's own text
loader (only for trying it without the plugin: the plugin renames a text.json it finds to text.json.old). Rows with an empty Mod EN keep the game's own text. With --proposed, a message's Proposed text
(the Messages sheet's column of suggested rewrites, if it has one) is used in place of its Mod EN, to try the
suggestions in the game before taking them into Mod EN.

Only Python's standard library is used (Python 3.8 or newer).
"""
import json
import os
import re
import sys
import textwrap
import zipfile
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
NS = {
    "table": "urn:oasis:names:tc:opendocument:xmlns:table:1.0",
    "text": "urn:oasis:names:tc:opendocument:xmlns:text:1.0",
    "office": "urn:oasis:names:tc:opendocument:xmlns:office:1.0",
}
T = "{%s}" % NS["text"]
TB = "{%s}" % NS["table"]
ITEM_NAME_MAX = 22   # param/item_nam.prm: 23 16-bit words for the name, its end mark included
SPELL_NAME_MAX = 23  # param/magic.prm: 24
SPELL_KINDS = {"Spell", "Weapon spell", "Sword shockwave"}
# what the US font has: printable ASCII; a few typographic characters are turned into it (as the game does)
TYPOGRAPHIC = {"…": "...", "‘": "'", "’": "'", "“": '"', "”": '"', "–": "-",
               "—": "-", " ": " ", "　": " "}


def cell_text(cell):
    """A cell's text: its paragraphs joined by new lines, with ODF's space and line-break elements."""
    def walk(node):
        out = [node.text or ""]
        for child in node:
            tag = child.tag
            if tag == T + "s":
                out.append(" " * int(child.get(T + "c", "1")))
            elif tag == T + "tab":
                out.append("\t")
            elif tag == T + "line-break":
                out.append("\n")
            else:
                out.append(walk(child))
            out.append(child.tail or "")
        return "".join(out)
    return "\n".join(walk(p) for p in cell.findall(T + "p"))


def read_sheets(path, wanted):
    with zipfile.ZipFile(path) as z:
        root = ET.fromstring(z.read("content.xml"))
    sheets = {}
    for table in root.iter(TB + "table"):
        name = table.get(TB + "name")
        if name not in wanted:
            continue
        rows = []
        for row in table.iter(TB + "table-row"):
            values = []
            for cell in row:
                if cell.tag not in (TB + "table-cell", TB + "covered-table-cell"):
                    continue
                repeat = int(cell.get(TB + "number-columns-repeated", "1"))
                text = cell_text(cell)
                values.extend([text] * min(repeat, 64))
            if any(values):
                rows.append(values)
        sheets[name] = rows
    return sheets


def columns(rows, *names):
    header = rows[0]
    try:
        return [header.index(n) for n in names]
    except ValueError as e:
        sys.exit("the sheet has no column %s (columns: %s)" % (e, ", ".join(header)))


def get(row, i):
    return row[i] if i < len(row) else ""


def wrap(text, width):
    lines = []
    for para in text.split("\n"):
        if para == "":
            lines.append("")
        else:
            lines.extend(textwrap.wrap(para, width, break_long_words=False, break_on_hyphens=False) or [""])
    return "\n".join(lines)


def plain(text):
    return "".join(TYPOGRAPHIC.get(c, c) for c in text)


def number(text):
    try:
        return int(float(text))
    except ValueError:
        return None


def by_mask(values):
    """A text for each of the 16 mixes of toggles -> the toggles it depends on ("d", bits) and its text for each mix
    of those ("v", in order of the mixes' numbers; null keeps the game's own); a plain string when it never changes"""
    d = 0
    for bit in (1, 2, 4, 8):
        if any(values[m] != values[m ^ bit] for m in range(16)):
            d |= bit
    if d == 0:
        return values[0]
    bits = [b for b in (1, 2, 4, 8) if d & b]
    v = []
    for n in range(1 << len(bits)):
        m = sum(b for i, b in enumerate(bits) if n >> i & 1)
        v.append(values[m])
    return {"d": d, "v": v}


def build_toggles(sheets, problems):
    """text_toggles.json: every message and name the toggles change, for each mix of toggles (toggles.py)"""
    import toggles as tg

    rows = sheets["Names"]
    c_kind, c_rec, c_us, c_fix, c_en = columns(rows, "Kind", "Record", "Current US", "US Fixed", "Mod EN")
    named, items, spells = [], {}, {}
    for row in rows[1:]:
        kind, record = get(row, c_kind), number(get(row, c_rec))
        if record is None or not (kind == "Item" or kind in SPELL_KINDS):
            continue
        us_game = get(row, c_us).strip()
        us = plain(get(row, c_fix).strip()) or us_game
        en = plain(get(row, c_en).strip())
        toggle = tg.NAME_TOGGLE.get((kind, str(record)), "items")
        if kind == "Item" or kind == "Spell":
            if not re.search(r"[\u3040-\u30ff\u4e00-\u9fff]", us):
                named.append((en, toggle, us, en))
        bit = tg.TOGGLE_BITS[toggle]
        values = []
        for mask in range(16):
            text = en if (mask & bit and en) else us
            values.append(None if text == us_game else text)
        table = items if kind == "Item" else spells
        value = by_mask(values)
        if value is not None:
            table[str(record)] = value

    tagger = tg.Tagger(named)
    rows = sheets["Messages"]
    c_id, c_cat, c_jp, c_us, c_fix, c_en, c_wrap = columns(
        rows, "Id", "Category", "Japanese", "Current US", "US Fixed", "Mod EN", "Wrap at")
    messages = {}
    for row in rows[1:]:
        ident = number(get(row, c_id))
        if ident is None:
            continue
        key = "M%d" % ident
        us_game = get(row, c_us).replace("\r", "")
        us = get(row, c_fix).replace("\r", "") or us_game
        en = get(row, c_en).replace("\r", "")
        if not en.strip():
            en = ""
        m = re.match(r"\s*(\d+)", get(row, c_wrap))
        width = int(m.group(1)) if m else None
        m = re.search(r"\((\d+) lines?", get(row, c_wrap))
        room = int(m.group(1)) if m else None
        chronicle = get(row, c_cat) == "Chronicle page"
        jp = get(row, c_jp)
        tu, te = tagger.tag(key, us, "us", jp), tagger.tag(key, en, "en", jp)
        values = []
        for mask in range(16):
            if mask & tg.TRANSLATION and en:
                text = plain(tagger.fill(te, mask))
                if width:
                    text = wrap(text, width)
            else:
                text = tagger.fill(tu, mask)
                if text == us_game:
                    values.append(None)
                    continue
                text = plain(text)
                if width:
                    text = tg.reflow(text, width, chronicle)
            for line in text.split("\n"):
                if width and len(line) > width:
                    problems.append("%s (toggles %s): a word longer than %d characters" % (key, mask_name(mask), width))
                    break
            if room and len(text.split("\n")) > room:
                problems.append("%s (toggles %s): %d lines, where there is room for %d" % (
                    key, mask_name(mask), len(text.split("\n")), room))
            values.append(text)
        value = by_mask(values)
        if value is not None:
            messages[str(ident)] = value
    for key, side, word, cands, why in tagger.notes:
        problems.append("%s: the %s word %r could be %s (%s); taken as %s" % (
            key, "US" if side == "us" else "Mod EN", word, " or ".join(cands), why, cands[0]))
    return {"toggles": ["translation", "characters", "items", "terms"], "messages": messages, "items": items,
            "spells": spells}


def mask_name(mask):
    names = ["translation", "characters", "items", "terms"]
    on = [n for i, n in enumerate(names) if mask >> i & 1]
    return "+".join(on) if on else "all off"


def main():
    args = sys.argv[1:]
    proposed = "--proposed" in args
    text_json = "--text-json" in args
    args = [a for a in args if a not in ("--proposed", "--text-json")]
    if args:
        workbook = args[0]
    else:
        found = sorted(f for f in os.listdir(HERE) if f.lower().endswith(".ods"))
        found.sort(key=lambda f: f != "KF4_retranslation.ods")
        if not found:
            sys.exit("no .ods workbook in %s; give its path: python build_text.py WORKBOOK.ods" % HERE)
        workbook = os.path.join(HERE, found[0])
    sheets = read_sheets(workbook, {"Messages", "Names"})
    if "Messages" not in sheets or "Names" not in sheets:
        sys.exit("%s has no Messages or Names sheet" % workbook)

    problems = []
    messages = {}
    rows = sheets["Messages"]
    c_id, c_en, c_wrap = columns(rows, "Id", "Mod EN", "Wrap at")
    c_proposed = rows[0].index("Proposed") if proposed and "Proposed" in rows[0] else None
    if proposed and c_proposed is None:
        sys.exit("--proposed: the Messages sheet has no Proposed column")
    for row in rows[1:]:
        ident, text = number(get(row, c_id)), get(row, c_en)
        if c_proposed is not None and get(row, c_proposed).strip():
            text = get(row, c_proposed)
        if ident is None or not text.strip():
            continue
        text = plain(text.replace("\r", ""))
        m = re.match(r"\s*(\d+)", get(row, c_wrap))
        width = int(m.group(1)) if m else None
        if width:
            text = wrap(text, width)
            long_lines = [line for line in text.split("\n") if len(line) > width]
            if long_lines:
                problems.append("M%d: a word longer than %d characters" % (ident, width))
        m = re.search(r"\((\d+) lines?", get(row, c_wrap))
        if m and len(text.split("\n")) > int(m.group(1)):
            problems.append("M%d: %d lines, where there is room for %s" % (ident, len(text.split("\n")), m.group(1)))
        bad = sorted({c for c in text if not (" " <= c <= "~") and c != "\n"})
        if bad:
            problems.append("M%d: characters the font lacks, shown as '?': %s" % (ident, "".join(bad)))
        messages[str(ident)] = text

    items, spells = {}, {}
    rows = sheets["Names"]
    c_kind, c_rec, c_en = columns(rows, "Kind", "Record", "Mod EN")
    for row in rows[1:]:
        kind, record, text = get(row, c_kind), number(get(row, c_rec)), plain(get(row, c_en).strip())
        if record is None or not text:
            continue
        if kind == "Item":
            table, most = items, ITEM_NAME_MAX
        elif kind in SPELL_KINDS:
            table, most = spells, SPELL_NAME_MAX
        else:
            continue
        if len(text) > most:
            problems.append("%s %d: %r is over %d characters and will be cut" % (kind, record, text, most))
        table[str(record)] = text

    toggles = build_toggles(sheets, problems)

    if text_json:
        out = os.path.join(HERE, "text.json")
        with open(out, "w", encoding="utf-8", newline="\n") as f:
            json.dump({"messages": messages, "items": items, "spells": spells}, f, ensure_ascii=False, indent=1)
            f.write("\n")
        print("%s: %d messages, %d item names, %d spell names (everything on)" % (
            out, len(messages), len(items), len(spells)))
    print("from %s%s" % (os.path.basename(workbook), " (with the Proposed column)" if proposed else ""))
    out = os.path.join(HERE, "text_toggles.json")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump(toggles, f, ensure_ascii=False, separators=(",", ":"))
        f.write("\n")
    print("%s: %d messages, %d item names, %d spell names that the toggles change" % (
        out, len(toggles["messages"]), len(toggles["items"]), len(toggles["spells"])))
    for p in problems:
        print("  note: " + p)


if __name__ == "__main__":
    main()

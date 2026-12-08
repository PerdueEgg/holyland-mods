#!/usr/bin/env python3
"""Builds text.json for Holyland's mod loader from the KF4 re-translation workbook.

    python build_text.py [--proposed] [WORKBOOK.ods]

With no argument it reads the .ods workbook in this folder (KF4_retranslation.ods first). It takes the
Mod EN column of the Messages sheet (by Id) and of the Names sheet (items by Record; spells by Record),
wraps each message at its Wrap at width the way the game needs (the game breaks lines only where the text
says, except in the menus that word-wrap item and spell descriptions themselves), and writes text.json next
to this script. Rows with an empty Mod EN keep the game's own text. With --proposed, a message's Proposed text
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


def main():
    args = sys.argv[1:]
    proposed = "--proposed" in args
    args = [a for a in args if a != "--proposed"]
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

    out = os.path.join(HERE, "text.json")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        json.dump({"messages": messages, "items": items, "spells": spells}, f, ensure_ascii=False, indent=1)
        f.write("\n")
    print("%s: %d messages, %d item names, %d spell names, from %s%s" % (
        out, len(messages), len(items), len(spells), os.path.basename(workbook),
        " (with the Proposed column)" if proposed else ""))
    for p in problems:
        print("  note: " + p)


if __name__ == "__main__":
    main()

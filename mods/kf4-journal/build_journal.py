#!/usr/bin/env python3
"""Builds journal.json for the journal mod from the bestiary workbook (KF4_bestiary.ods).

    python build_journal.py [WORKBOOK.ods]

With no argument it reads the .ods workbook in this folder. It takes the Bestiary sheet's rows with Show = yes,
in Order, and writes them to journal.json next to this script: Name EN and Description EN for the game's US text, and
Name EN (retranslation) with the description's {Terms} in the retranslation's names (the Terms sheet), which the
journal uses when the kf4-retranslation mod is on. A row with no Name EN keeps a filler name ("Creature 27").

Only Python's standard library is used (Python 3.8 or newer).
"""
import json
import os
import re
import sys
import zipfile
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
NS = {
    "table": "urn:oasis:names:tc:opendocument:xmlns:table:1.0",
    "text": "urn:oasis:names:tc:opendocument:xmlns:text:1.0",
}
T = "{%s}" % NS["text"]
TB = "{%s}" % NS["table"]
# the page's font has these: the rest of what the description holds is kept as it is
TYPOGRAPHIC = {"\u00a0": " ", "\u3000": " "}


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



def number(text):
    try:
        return int(float(text))
    except ValueError:
        return None


TERM = re.compile(r"(?:\b(A|a|An|an) )?\{(\w+)\}")
VARIANT = "retranslation"     # the second set of names, used when its mod is on
VARIANT_MOD = "kf4-retranslation"
# The Retranslation's toggles (its toggles.py): an entry's name and description for each mix of Character Names (2) and
# Enemies and Terms (8). The names are enemies' (terms); in a description each {Term} follows its toggle: these are
# people, the rest terms.
CHARACTERS, TERMS = 2, 8
CHARACTER_TERMS = {"Serrak", "Myu"}


def map_model(cell, problems, ident):
    """The Map Model column: "MAP:RECORD" (33:45), the model shown being that map record's own, with that map's textures:
    a creature that is part of its map (the Greater Vomi, a face in the mountain); blank: its own model"""
    cell = cell.strip()
    if not cell:
        return {}
    m = re.match(r"^(\d+)\s*:\s*(\d+)$", cell)
    if not m:
        problems.append("type %d: Map Model %r is not MAP:RECORD" % (ident, cell))
        return {}
    return {"record": [int(m.group(1)), int(m.group(2))]}


def light(cell, problems, ident):
    """The Lighting column: "MAP:BLOCK" (40:0), the model lit by that map's light block as in the game; blank: the
    journal's own light"""
    cell = cell.strip()
    if not cell:
        return {}
    m = re.match(r"^(\d+)\s*:\s*(\d+)$", cell)
    if not m or int(m.group(2)) > 31:
        problems.append("type %d: Lighting %r is not MAP:BLOCK (block 0 to 31)" % (ident, cell))
        return {}
    return {"light": [int(m.group(1)), int(m.group(2))]}


def fill(text, terms, which, problems, ident):
    def one(m):
        article, term = m.group(1), m.group(2)
        if term not in terms:
            problems.append("type %d: no term {%s} in the Terms sheet" % (ident, term))
            return m.group(0)
        word = terms[term][which(term) if callable(which) else which]
        if article:  # "a" or "an" as the word put in wants ("an Ophidian", "a Widda")
            article = article[0] + ("n" if word[:1].lower() in "aeiou" else "")
            return article + " " + word
        return word
    return TERM.sub(one, text)


def by_toggles(name, name_rt, text, terms, problems, kind):
    """{"d": the toggles the entry depends on, "v": [{"name", "text"} for each mix of them]} (the Retranslation's
    text_toggles.json form); the Journal picks by the toggles the Retranslation has on"""
    values = []
    for mask in range(16):
        def which(term, mask=mask):
            return 1 if mask & (CHARACTERS if term in CHARACTER_TERMS else TERMS) else 0
        values.append({"name": name_rt if mask & TERMS else name,
                       "text": fill(text, terms, which, problems if mask == 0 else [], kind)})
    d = 0
    for bit in (1, 2, 4, 8):
        if any(values[m] != values[m ^ bit] for m in range(16)):
            d |= bit
    bits = [b for b in (1, 2, 4, 8) if d & b]
    return {"d": d, "v": [values[sum(b for i, b in enumerate(bits) if n >> i & 1)] for n in range(1 << len(bits))]}


def main():
    if len(sys.argv) > 1:
        workbook = sys.argv[1]
    else:
        found = sorted(f for f in os.listdir(HERE) if f.lower().endswith(".ods"))
        if not found:
            sys.exit("no .ods workbook in %s; give its path: python build_journal.py WORKBOOK.ods" % HERE)
        workbook = os.path.join(HERE, found[0])
    sheets = read_sheets(workbook, {"Bestiary", "Terms", "People"})
    rows = sheets.get("Bestiary")
    if not rows:
        sys.exit("%s has no Bestiary sheet" % workbook)
    terms = {}
    for row in (sheets.get("Terms") or [])[1:]:
        if get(row, 0).strip():
            terms[get(row, 0).strip()] = (get(row, 1), get(row, 2) or get(row, 1))
    c_order, c_type, c_show, c_name, c_name_rt, c_jp, c_text = columns(
        rows, "Order", "Type", "Show", "Name EN", "Name EN (retranslation)", "Name JP", "Description EN")
    c_zoom = rows[0].index("Zoom") if "Zoom" in rows[0] else None
    c_light = rows[0].index("Lighting") if "Lighting" in rows[0] else None
    c_record = rows[0].index("Map Model") if "Map Model" in rows[0] else None
    problems = []
    entries = []
    for row in rows[1:]:
        kind = number(get(row, c_type))
        if kind is None or get(row, c_show).strip().lower() not in ("yes", "y", "1", "true"):
            continue
        text = get(row, c_text).replace("\r", "")
        for a, b in TYPOGRAPHIC.items():
            text = text.replace(a, b)
        order = number(get(row, c_order))
        try:
            zoom = float(get(row, c_zoom)) if c_zoom is not None and get(row, c_zoom).strip() else 1.0
        except ValueError:
            zoom = 1.0
        name = get(row, c_name).strip() or "Creature %d" % kind
        entries.append((order if order is not None else 9999, len(entries), {
            "type": kind,
            "name": name,
            "name_jp": get(row, c_jp).strip(),
            "text": fill(text.strip(), terms, 0, problems, kind),
            "zoom": zoom,
            **light(get(row, c_light) if c_light is not None else "", problems, kind),
            **map_model(get(row, c_record) if c_record is not None else "", problems, kind),
            VARIANT: {
                "name": get(row, c_name_rt).strip() or name,
                "text": fill(text.strip(), terms, 1, problems, kind),
            },
            "toggles": by_toggles(name, get(row, c_name_rt).strip() or name, text.strip(), terms, problems, kind),
        }))
    entries.sort(key=lambda e: (e[0], e[1]))
    # the People sheet: its pages in Order (the People tab's order)
    people = []
    prows = sheets.get("People") or []
    if prows:
        p_order, p_page = columns(prows, "Order", "Page")
        # optional: Model ("MAP:OBJECT", a map object's model for a person with none of their own: Serrak's statue)
        # and Lighting ("MAP:BLOCK" as in the Bestiary, or "R,G,B" the journal's own lights in that colour)
        p_model = prows[0].index("Model") if "Model" in prows[0] else None
        p_light = prows[0].index("Lighting") if "Lighting" in prows[0] else None
        for i, row in enumerate(prows[1:]):
            page, order = number(get(row, p_page)), number(get(row, p_order))
            if page is None:
                continue
            entry = page
            model = get(row, p_model).strip() if p_model is not None else ""
            lighting = get(row, p_light).strip() if p_light is not None else ""
            if model or lighting:
                entry = {"page": page}
                m = re.fullmatch(r"(\d+)\s*:\s*(\d+)", model)
                if m:
                    entry["object"] = [int(m.group(1)), int(m.group(2))]
                elif model:
                    problems.append("People page %d: Model %r is not MAP:OBJECT" % (page, model))
                m = re.fullmatch(r"(\d+)\s*:\s*(\d+)", lighting)
                c = [x.strip() for x in lighting.split(",")]
                if m:
                    entry["light"] = [int(m.group(1)), int(m.group(2)) & 31]
                elif len(c) == 3 and all(re.fullmatch(r"\d+(\.\d+)?", x) for x in c):
                    entry["light"] = [float(x) for x in c]
                elif lighting:
                    problems.append("People page %d: Lighting %r is not MAP:BLOCK or R,G,B" % (page, lighting))
                if len(entry) == 1:
                    entry = page
            people.append((order if order is not None else 9999, i, entry))
        people.sort(key=lambda p: (p[0], p[1]))
    out = os.path.join(HERE, "journal.json")
    with open(out, "w", encoding="utf-8") as f:
        json.dump({"variants": {VARIANT: VARIANT_MOD}, "bestiary": [e[2] for e in entries],
                   "people": [p[2] for p in people]}, f,
                  ensure_ascii=False, indent=1)
        f.write("\n")
    for p in sorted(set(problems)):
        print("  " + p)
    print("%s: %d bestiary entries, %d people, from %s" % (out, len(entries), len(people), os.path.basename(workbook)))


if __name__ == "__main__":
    main()

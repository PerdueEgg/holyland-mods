"""The Retranslation's sign pictures for each mix of its toggles: sign_pictures/ and signs.json in the mod's folder.

    python3 build_signs.py MOD_FOLDER [ID ...]

For each sign (signs_data.py): with the Translation toggle on, the retranslation's text; off, the US text (on the US
picture's layout). Inside either, the names the other toggles swap (the mod's toggles.py), in their US or retranslated
form. A version that is the US text with US names is the game's own picture (null in signs.json). The all-on
pictures already in MOD_FOLDER/sign_pictures (from make_signs.py) are kept; the rest are drawn with make_signs.py's
make() and to_tm2(). Needs the fonts and the extracted pictures make_signs.py needs (KF4_SIGNS_DIR).

signs.json: {"<id>": {"d": the toggles it depends on (bits), "v": [the picture's name for each mix of those, or
null]}}, as text_toggles.json's messages. A picture NAME is sign_pictures/NAME.png (4x) and sign_pictures/NAME.tm2.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_signs  # noqa: E402
from signs_data import S  # noqa: E402


def fit(text, original):
    """A line a longer name has made much longer than the sign's longest line breaks after its comma ("Serrak Sou,
    Mansion of the Howling Winds"), so the lettering keeps the sign's size"""
    longest = max(len(line) for line in original.split("\n"))
    lines = []
    for line in text.split("\n"):
        if len(line) > longest + 3 and ", " in line:
            head, tail = line.split(", ", 1)
            lines += [head + ",", tail]
        else:
            lines.append(line)
    return "\n".join(lines)


def main():
    mod = sys.argv[1]
    want = {int(x) for x in sys.argv[2:]}
    sys.path.insert(0, mod)
    import toggles as tg

    out = os.path.join(mod, "sign_pictures")
    os.makedirs(out, exist_ok=True)
    tagger = tg.Tagger([])
    table = {}
    made = kept = 0
    for n, jp, us_text, mod_text, note in S:
        if n in make_signs.SKIP or not mod_text or mod_text.startswith("(left in"):
            continue
        us_text = make_signs.US_BREAKS.get(n, us_text)
        key = "M%d" % n
        tu = tagger.tag(key, us_text, "us", jp)
        te = tagger.tag(key, mod_text, "en", jp)
        values = []
        for mask in range(16):
            if mask & tg.TRANSLATION:
                text, ref = tagger.fill(te, mask), "jp"
                text = fit(text, mod_text)
            else:
                text, ref = tagger.fill(tu, mask), "us"
                if text == us_text:
                    values.append(None)  # (the game's own picture)
                    continue
                text = fit(text, us_text)
            values.append((ref, text))
        # name each distinct picture: the all-on one mNNNN, the others mNNNN_<mask>
        names = {}
        for mask in sorted(range(16), key=lambda m: -m):
            v = values[mask]
            if v is not None and v not in names:
                names[v] = "m%04d" % n if mask == 15 else "m%04d_%d" % (n, mask)
        for (ref, text), name in names.items():
            png = os.path.join(out, name + ".png")
            if os.path.exists(png) and (name == "m%04d" % n or not (want and n in want)):
                kept += 1
                continue
            if want and n not in want and os.path.exists(png):
                continue
            big = make_signs.make(n, text, ref)
            big.save(png)
            with open(os.path.join(out, name + ".tm2"), "wb") as f:
                f.write(make_signs.to_tm2(n, big))
            made += 1
            print("  m%04d: %s %r" % (n, name, text.replace("\n", " / ")[:70]), flush=True)
        import build_text  # (by_mask: the same form as text_toggles.json)
        table[str(n)] = build_text.by_mask([None if v is None else names[v] for v in values])
    with open(os.path.join(mod, "signs.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(table, f, indent=0, separators=(",", ":"))
        f.write("\n")
    print("signs.json: %d signs; %d pictures drawn, %d kept" % (len(table), made, kept))


if __name__ == "__main__":
    main()

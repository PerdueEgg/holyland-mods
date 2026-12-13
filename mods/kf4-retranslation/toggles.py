"""The Retranslation's toggles: which names follow which toggle, how they are found in the text, and how a message is
put together for any mix of toggles. Used by build_text.py.

Toggles (bits): TRANSLATION 1, CHARACTERS 2, ITEMS 4, TERMS 8. A message's text is the US text (US Fixed, else Current
US) or the Mod EN text by the Translation toggle; inside it, each name found is shown in its US or Mod EN form by its
own toggle. Names are found when the text is built, so the workbook's columns stay plain text.

A name: an id, its toggle, and its forms, each a pair (US text, Mod EN text). The first form whose US text matches is
used for a US match (likewise for Mod EN). `jp` holds Japanese words that tell names apart where the US text uses one
word for several (Widda: the Ophidians, the Evil Eye stones; Serrak: Serrak Sou, the Healer).
"""
import re

TRANSLATION, CHARACTERS, ITEMS, TERMS = 1, 2, 4, 8
TOGGLE_BITS = {"translation": TRANSLATION, "characters": CHARACTERS, "items": ITEMS, "terms": TERMS}

# ---- the names in running text -----------------------------------------------------------------------------------
# (id, toggle, forms [(US, Mod EN), ...], jp markers)
NAMES = [
    # peoples, places and things
    ("Heliodor", "terms", [("Heladin", "Heliodor")], []),
    ("Ophidian", "terms", [("Widda", "Ophidians"), ("Widda", "Ophidian"), ("Widdas", "Ophidians")], ["オフディアン", "女王"]),
    ("Evil Eye", "terms", [("Widda", "Evil Eye")], ["魔眼"]),
    ("King of Darkness", "terms", [("Dark One", "King of Darkness")], []),
    ("Dark Ones", "terms", [("Dark Folk", "Dark Ones"), ("Dark folk", "Dark Ones")], []),
    ("dark people", "terms", [("Dark People", "dark people")], []),
    ("Land of Calamity", "terms", [("Cursed Land", "Land of Calamity")], []),
    ("Temple of Vows", "terms", [("Shrine of Oath", "Temple of Vows")], ["誓いの神殿"]),
    ("Shrine of Light", "terms", [("Palace of Oath", "Shrine of Light"), ("Shrine of Light", "Shrine of Light")],
     ["光の祠"]),
    ("shrine of darkness", "terms", [("Palace of Darkness", "shrine of darkness")], []),
    ("Hall of Five Staves", "terms", [("Hall of Five Wands", "Hall of Five Staves")], []),
    ("throne room", "terms", [("King's Throne", "throne room"), ("King's Room", "throne room")], []),
    ("Truesilver Gate", "terms", [("Silver Gate", "Truesilver Gate")], []),
    ("Manor of Howling Wind", "terms", [("Mansion of the Howling Winds", "Manor of Howling Wind")], []),
    ("Sage", "terms", [("Wise Sage", "Sage")], []),
    ("Smeltery", "terms", [("Refinery", "Smeltery")], []),
    ("forest keeper", "terms", [("Forest Golems", "forest keepers"), ("Forest Golem", "forest keeper")], []),
    ("Genea", "terms", [("Geneans", "Genea"), ("Genean", "Genea")], []),
    ("Homeward Guidepost", "terms", [("Markers", "Homeward Guideposts"), ("Marker", "Homeward Guidepost")], []),
    ("Guide Staff", "terms", [("Wand of Guidance", "Guide Staff")], []),
    ("Art of Passage", "terms", [("Power of Passage", "Art of Passage")], []),
    ("passage circle", "terms", [("symbol of passage", "passage circle")], []),
    ("relic", "terms", [("Icon", "relic")], ["祭器"]),
    ("Machinist", "terms", [("Engineers", "Machinists"), ("Engineer", "Machinist")], []),
    ("Dark Witch", "terms", [("Dark Succubus", "Dark Witch")], []),
    ("dark giant", "terms", [("Giants", "dark giants"), ("Giant", "dark giant")], ["巨人"]),
    ("dark mage", "terms", [("Dark Magician", "dark mage")], []),
    ("Battlefield Ruins", "terms", [("Old Battlefield", "Battlefield Ruins")], []),
    ("Treasure Hall", "terms", [("Treasure House", "Treasure Hall")], []),

    # people, and titles that stand for a person
    ("Krose Icht", "characters", [("Sword Master Septiego", "Krose, Master of Swords"), ("Septiego", "Krose Icht"), ("Septiego", "Krose"), ("Septiego", "Icht")], []),
    ("Master of Swords", "characters", [("Sword Master", "Master of Swords")], []),
    ("Zwaik", "characters", [("Zastari, Endless Keys", "Zwaik of the Thousand Keys"), ("Zastari", "Zwaik")], []),
    ("Sphora Myu", "characters", [("Lord Myu", "Sphora Myu"), ("Myu", "Myu"), ("Lord Myu", "Sphora")], []),
    ("Orson", "characters", [("Oricalum", "Orson")], []),
    ("Serrak Sou", "characters", [("Serrak Rezmach", "Serrak Sou"), ("Serrak", "Serrak")], ["セラク"]),
    ("Healer", "characters", [("Serrak", "Healer")], ["癒し手"]),
    ("Elijah", "characters", [("Akryal", "Elijah")], []),
    ("Joan Souk", "characters", [("Marcus Zan", "Joan Souk"), ("Marcus", "Joan")], []),
    ("Gil Killian", "characters", [("Shane Floyd", "Gil Killian")], []),
    ("Matthew Bernard", "characters", [("David Bunch", "Matthew Bernard")], []),
    ("Adeline Genet", "characters", [("Lynn Genne", "Adeline Genet")], []),
    ("Elaine Genet", "characters", [("Sharyl Genne", "Elaine Genet")], []),
    ("Atley Genet", "characters", [("Edward Genne", "Atley Genet")], []),
    ("Woze Taft", "characters", [("Duhrin Pathwarden", "Woze Taft")], []),
    ("Giori Harmany", "characters", [("Cecile Yeala", "Giori Harmany")], []),
    ("Derin Gandle", "characters", [("Harmurah Forgefist", "Derin Gandle")], []),
    ("Hert Bax", "characters", [("JaMarc Neeley", "Hert Bax")], []),
    ("Edmie Luckless", "characters", [("Chad Breshears", "Edmie Luckless")], []),
    ("Cecil Burley", "characters", [("Oagh Burleigh", "Cecil Burley")], []),
    ("Olf Os", "characters", [("Mista Fopa", "Olf Os")], []),
    ("Linus Grese", "characters", [("Belric Psytar", "Linus Grese")], []),
    ("Giorgi Kaliev", "characters", [("Lee Maynor", "Giorgi Kaliev")], []),
    ("Beo Mordin", "characters", [("Ramirez Martin", "Beo Mordin")], []),
    ("Ost Lukin", "characters", [("Paul Hutchison", "Ost Lukin")], []),
    ("Emil Et", "characters", [("Aeaine Vigil", "Emil Et")], []),
    ("Wallis Madsen", "characters", [("Joshua Griffin", "Wallis Madsen")], []),
    ("Alan Pavlov", "characters", [("John Park", "Alan Pavlov")], []),
    ("Rod Lithgow", "characters", [("Lyle Kagada", "Rod Lithgow")], []),
    ("Kyle Rector", "characters", [("Kyle Campbell", "Kyle Rector")], []),
    ("Formless Forest Folk", "characters", [("Arx Angelos", "Formless Forest Folk")], []),
    ("Voiceless Voice", "characters", [("King of the Forest folk", "Voiceless Voice")], []),
    ("Voice from Antiquity", "characters", [("Will of the Dark folk", "Voice from Antiquity")], []),
]

# items and spells named after a term or a person follow that toggle (Names sheet: Kind, Record)
NAME_TOGGLE = {
    ("Item", "4"): "terms", ("Item", "22"): "terms", ("Item", "52"): "terms", ("Item", "147"): "terms",
    ("Item", "212"): "terms", ("Item", "353"): "terms", ("Item", "362"): "terms", ("Item", "372"): "terms",
    ("Item", "2"): "characters", ("Item", "47"): "characters", ("Item", "55"): "characters",
}

# a name the Japanese markers cannot place, by message: (message key, the US word) -> name id
OVERRIDES = {("M712", "Widda"): "Ophidian", ("M3906", "Widda"): "Ophidian", ("M3911", "Widda"): "Ophidian", ("M4752", "Widda"): "Ophidian"}

def reflow(text, width, keep_first_line=False):
    """A US message whose names changed, wrapped again at `width`: its lines were broken by hand for the old names.
    Pages (blank lines) stay; a chronicle page keeps its heading line."""
    import textwrap
    pages = []
    for page in text.split("\n\n"):
        lines = page.split("\n")
        head = [lines.pop(0)] if keep_first_line and len(lines) > 1 else []
        body = " ".join(l.strip() for l in lines)
        pages.append("\n".join(head + (textwrap.wrap(body, width, break_long_words=False, break_on_hyphens=False)
                                        or [""])))
    return "\n\n".join(pages)


def distinctive(name):
    """Two words or more, or a word no dictionary has (Volcannon)"""
    return " " in name.strip() or name.lower() not in COMMON


COMMON = set("""light dark cure bow bolts bolt fountain eye fireball falling freezing club charm pickaxe arrow arrows
bone scale claw herb herbs antidote torch candle key map sword shield helm armor gloves greaves boots ring bracelet
collar necklace dagger axe spear staff wand mace hammer knife flail crossbow rapier""".split())

SLOT = re.compile("\x01([^\x02]*)\x02")


class Tagger:
    def __init__(self, item_names):
        """item_names: [(id, toggle, US name, Mod EN name)] for the item and spell names (mentions in text)"""
        self.names = {}
        self.exact = set()  # (names found only with their own capitals)
        self.us_forms, self.en_forms = [], []  # (text, id, form index)
        for nid, toggle, forms, jp in NAMES:
            self.names[nid] = (toggle, forms, jp)
        for nid, toggle, us, en in item_names:
            # (a name that is a plain word, like Light or Bow, is not looked for in running text)
            if us and en and us != en and nid not in self.names and distinctive(us) and distinctive(en):
                self.names[nid] = (toggle, [(us, en)], [])
                self.exact.add(nid)
        for nid, (toggle, forms, jp) in self.names.items():
            for i, (us, en) in enumerate(forms):
                self.us_forms.append((us, nid, i))
                self.en_forms.append((en, nid, i))
        # longest first, so "Zastari, Endless Keys" wins over "Zastari"
        self.us_forms.sort(key=lambda f: -len(f[0]))
        self.en_forms.sort(key=lambda f: -len(f[0]))
        self.notes = []

    def _pattern(self, text, exact=False):
        first = re.escape(text[0])
        if text[0].isalpha() and not exact:  # (a lowercase name may open a sentence)
            first = "[%s%s]" % (text[0].lower(), text[0].upper())
        # (the US text breaks its lines by hand, sometimes inside a name: "the Dark\nOne")
        rest = r"[ \n]".join(re.escape(w) for w in text[1:].split(" "))
        return re.compile(r"(?<![A-Za-z'])" + first + rest + r"(?![A-Za-z])")

    def tag(self, key, text, side, japanese):
        """Marks each name in `text` (side "us" or "en") as \\x01id|form|matched\\x02"""
        if not text:
            return text
        forms = self.us_forms if side == "us" else self.en_forms
        taken = []  # (start, end, slot)
        seen = set()
        for word, nid, i in forms:
            if not word or (word, nid) in seen:
                continue
            seen.add((word, nid))
            for m in self._pattern(word, nid in self.exact).finditer(text):
                if any(a < m.end() and m.start() < b for a, b, _ in taken):
                    continue
                choice = self._choose(key, word, side, japanese, m.group(0))
                if choice is None:
                    continue
                cid, ci = choice
                ci = self._number(cid, ci, side, text, m)
                taken.append((m.start(), m.end(), "\x01%s|%d|%s\x02" % (cid, ci, m.group(0))))
        out, at = [], 0
        for a, b, slot in sorted(taken):
            out.append(text[at:a])
            out.append(slot)
            at = b
        out.append(text[at:])
        return "".join(out)

    def _number(self, nid, i, side, text, m):
        """One US word for both a singular and a plural Mod EN name (Widda): the singular before a noun ("Widda
        archers") or after a/an, else the plural"""
        if side != "us":
            return i
        toggle, forms, _ = self.names[nid]
        same = [j for j, (us, en) in enumerate(forms) if us == forms[i][0]]
        if len(same) < 2:
            return i
        sing = [j for j in same if not forms[j][1].endswith("s")]
        plur = [j for j in same if forms[j][1].endswith("s")]
        if not sing or not plur:
            return i
        before, after = text[:m.start()], text[m.end():]
        if re.match(r"('s)?\s(Key|Chest|Door|egg|Queen|secret|head)\b", after) or \
                re.search(r"\b([Aa]n?|become)\s$", before):
            return sing[0]
        return plur[0]

    def _choose(self, key, word, side, japanese, matched):
        """Which name a word stands for: by the override, else the only name with that word, else the Japanese"""
        cands = []
        for nid, (toggle, forms, jp) in self.names.items():
            for i, (us, en) in enumerate(forms):
                if (us if side == "us" else en) == word:
                    cands.append((nid, i))
                    break
        if len(cands) == 1:
            return cands[0]
        if (key, word) in OVERRIDES:
            nid = OVERRIDES[(key, word)]
            return next(c for c in cands if c[0] == nid)
        by_jp = [c for c in cands if any(j in japanese for j in self.names[c[0]][2])]
        if len(by_jp) == 1:
            return by_jp[0]
        self.notes.append((key, side, word, [c[0] for c in cands], "unclear: " + (
            "the Japanese names none of them" if not by_jp else "the Japanese names several")))
        return cands[0]

    def fill(self, tagged, mask):
        """The text for a mix of toggles: each name in its US or Mod EN form by its toggle. Only around a name that
        changed is anything else touched: a capital at the start of a sentence, and a/an before it."""
        out, at = [], 0
        for m in SLOT.finditer(tagged):
            out.append(tagged[at:m.start()])
            at = m.end()
            nid, i, matched = m.group(1).split("|", 2)
            toggle, forms, _ = self.names[nid]
            us, en = forms[int(i)]
            on = bool(mask & TOGGLE_BITS[toggle])
            want = en if on else us
            if matched.replace("\n", " ").lower() == want.lower():
                out.append(matched)  # (the side the text was written on keeps exactly what it said)
                continue
            before = "".join(out)
            if re.search(r"(^|[.!?][\"']?\s+|\n)$", before) or matched[0].isupper() and want[0].islower() \
                    and re.search(r"(^|[.!?:][\"']?\s+|\n)$", before):
                want = want[0].upper() + want[1:]
            a = re.search(r"\b([Aa])(n?) $", before)
            if a:
                art = "an" if want[0].lower() in "aeiou" else "a"
                if a.group(1).isupper():
                    art = art.capitalize()
                out[-1:] = []
                before = before[:a.start()] + art + " "
                out = [before]
            # possessive: "Marcus'" / "Widda's" around a name that now ends otherwise
            rest = tagged[at:]
            if rest.startswith("'s") and want.endswith("s"):
                want += "'"
                at += 2
            elif rest.startswith("'") and not rest.startswith("'s") and not want.endswith("s") \
                    and matched.endswith("s"):
                want += "'s"
                at += 1
            out.append(want)
        out.append(tagged[at:])
        return "".join(out)

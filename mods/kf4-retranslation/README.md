# King's Field IV Retranslation (Holyland mod)

A new English translation of King's Field: The Ancient City, made from the Japanese release (King's Field IV,
SLPS-25057), for the [Holyland](https://github.com/Voicedrew11/holyland) PC port. It covers every message, item
and spell description, lore page, character profile and line of dialogue, the item and spell names, and the
signs, gravestones and inscriptions, which are new pictures in the same style.

Each part has its own toggle, so you can mix the new translation with the names you know from the US release,
or the other way round. With every toggle off you get the US text with its typos and clear errors fixed.

## A draft: a translator or writer wanted

This translation is a draft. Most of it was written with AI (Claude) from the Japanese text, then edited by hand
in places. It tries to stay close to the Japanese, but no professional translator or editor has been through it yet,
so expect mistakes, odd readings and stiff lines. If you are a translator or a writer and would like to help polish
it, please [open an issue](https://github.com/PerdueEgg/holyland-mods/issues). Corrections from players are welcome
too.

## Install

1. Put this folder in Holyland's mods folder:
   - Windows: `%APPDATA%\darker-reality\mods\kf4-retranslation\`
   - Linux: `~/.local/share/darker-reality/mods/kf4-retranslation/`
2. Start the game, open the player menu (F1), **Mods**, and turn **Retranslation** on. It has code of its own (a
   plugin), so Holyland starts it off until you turn it on.
3. Choose the toggles there and start the game again: the text is put together when the game starts, so a change
   applies at the next start.

It needs Holyland 0.4.3 or newer with mod support (see the [main page](../../README.md)) and the US disc
(SLUS-20318).

**Updating from 1.0.x:** delete the old `kf4-retranslation` folder before putting this one in. The old version's
`text.json`, `files/msg` and `signs` would otherwise be read for one start before this version tidies them up.

## The toggles

| Toggle | On | Off |
|---|---|---|
| **Translation** | The new translation of every message, description, line of dialogue and sign | The US text, with its typos and clear errors fixed |
| **Character Names** | The names from the Japanese release: Krose Icht, Zwaik, Serrak Sou, Joan Souk... | The US names: Septiego, Zastari, Serrak Rezmach... |
| **Item and Spell Names** | The retranslated item and spell names | The US names |
| **Enemies and Terms** | Peoples, places, enemies and things: Ophidians, Heliodor, Homeward Guidepost... | The US ones: Widda, Heladin, Marker... |

Every name toggle works on every text, the US text included: with only Enemies and Terms on, the US dialogue
speaks of Ophidians. Items named after a people or a person follow that toggle, not Item and Spell Names, so the
names always agree (no Widda enemies next to an Ophidian Bow): Widda's Bow and the like follow Enemies and Terms;
Zastari's Map, Zastari's Key and Serrak's Key follow Character Names.

With the [kf4-journal](../kf4-journal) mod, the Journal's creature names and descriptions follow Enemies and
Terms and Character Names too. It can be on with [kf4-signs](../kf4-signs): this mod's signs then take the place of
the US ones wherever the toggles change a sign, and the rest stay kf4-signs' sharp US pictures.

## What is in it

- `bin/`: the plugin for Windows (`retranslation.dll`) and Linux (`retranslation.so`). At each start it reads the
  toggles and puts the game's text together from `text_toggles.json`, and picks each sign's picture from
  `signs.json`. It makes `files/msg/` and `signs/` in this folder itself (the signs in use) and keeps the game's
  own sign pictures in Holyland's `mod-data/kf4-retranslation/original/`, so it can put them back. It writes the
  toggles in use to `mod-data/kf4-retranslation/toggles.json`, which the Journal reads.
- `src/`: the plugin's source (C, built with Holyland's `holyland_add_mod`).
- `text_toggles.json`: every message and name the toggles change, for each mix of them (built from the workbook).
- `sign_pictures/`: the sign pictures for each mix of toggles (`mNNNN.tm2` at the game's size, `mNNNN.png` four
  times as fine for higher resolutions), and `signs.json`, which says which picture each mix uses. Made with
  `build_signs.py` in [tools/signs](../../tools/signs).
- `KF4_retranslation.ods`: the workbook. The Japanese, the US text, the fixed US text (**US Fixed**) and the new
  English (**Mod EN**) side by side, with notes, the glossary, the differences from the US translation, and the
  glyph table.
- `build_text.py` and `toggles.py`: build `text_toggles.json` from the workbook. `toggles.py` holds the table of
  names each toggle swaps.

## Changing the text

Edit the **Mod EN** column (the new translation) or the **US Fixed** column (the US text with fixes) of the
workbook (Messages and Names sheets), save it as .ods, then run

```
python build_text.py
```

in this folder (Python 3.8 or newer; nothing to install). Write the names as they are in each column (the US
names in US Fixed, the new ones in Mod EN): the script finds them through the table in `toggles.py` and swaps them
for each mix of toggles, fixing "a" and "an", possessives and the Widda's singular and plural on the way.

It wraps each message at its **Wrap at** width, because the game breaks lines only where the text says, and lists
anything that will not fit, in any mix:

- Wrap at 44: messages in the field (dialogue, notices). Lines are centered; a box shows 5 lines, then
  waits for a button.
- Wrap at 27: the Recollection chronicle pages, which the menu does not word-wrap. The page shows 7 lines and
  scrolls with up and down when there are more.
- Wrap at 51: Recollection profiles, and item and spell descriptions (the menus word-wrap those themselves).
- Wrap at 26: labels and names.
- Item names: 22 characters at most; spell names: 23.

An empty Mod EN keeps the US text for that message; an empty US Fixed keeps the disc's own. If you change a sign's
text, run `build_signs.py` too. Restart the game to see changes.

## Not covered

Menu labels and the title and game-over screens are pictures this mod leaves as they are on the US disc.

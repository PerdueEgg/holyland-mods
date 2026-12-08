# King's Field IV Retranslation (Holyland mod)

A new English translation of King's Field: The Ancient City, made from the Japanese release (King's Field IV,
SLPS-25057), for the [Holyland](https://github.com/Voicedrew11/holyland) PC port. It covers every message, item
and spell description, lore page, character profile and line of dialogue, the item and spell names, and the
signs, gravestones and inscriptions, which are new pictures in the same style.

## A draft: a translator or writer wanted

This translation is a draft. Most of it was written with AI (Claude) from the Japanese text, then edited by hand
in places. It tries to stay close to the Japanese, but no professional translator or editor has been through it yet,
so expect mistakes, odd readings and stiff lines. If you are a translator or a writer and would like to help polish
it, please [open an issue](https://github.com/PerdueEgg/holyland-mods/issues). Corrections from players are welcome
too.

## Install

1. Put this folder in Holyland's mods folder:
   - Windows: `%APPDATA%\holyland\mods\kf4-retranslation\`
   - Linux: `~/.local/share/holyland/mods/kf4-retranslation/`
2. Start the game. It is on from the start; turn it on or off in the player menu (F1), **Mods** (it applies at the
   next start).

It needs a Holyland with mod support (see the [main page](../../README.md)).

It works with the US disc (SLUS-20318). With the [kf4-journal](../kf4-journal) mod, the Journal uses this
translation's names. It can be on with [kf4-signs](../kf4-signs): this mod's signs then take the place of the US ones.

## What is in it

- `text.json`: the translation as the game reads it (built from the workbook; see below).
- `files/msg/mNNNN.tm2`: the signs and inscriptions in English, at the game's own size.
- `signs/mNNNN.png`: the same pictures four times as fine. Holyland draws these in their place, so the signs stay
  sharp at higher resolutions. Both are made with the generator in [tools/signs](../../tools/signs).
- `KF4_retranslation.ods`: the workbook. The Japanese, the US text and the new English (Mod EN) side by side,
  with notes, the glossary, the differences from the US translation, and the glyph table.
- `build_text.py`: builds `text.json` from the workbook.

## Changing the text

Edit the **Mod EN** column of the workbook (Messages and Names sheets), save it as .ods, then run

```
python build_text.py
```

in this folder (Python 3.8 or newer; nothing to install). It wraps each message at its **Wrap at** width,
because the game breaks lines only where the text says, and lists anything that will not fit:

- Wrap at 44: messages in the field (dialogue, notices). Lines are centered; a box shows 5 lines, then
  waits for a button.
- Wrap at 27: the Recollection chronicle pages, which the menu does not word-wrap. The page shows 7 lines and
  scrolls with up and down when there are more.
- Wrap at 51: Recollection profiles, and item and spell descriptions (the menus word-wrap those themselves).
- Wrap at 26: labels and names.
- Item names: 22 characters at most; spell names: 23.

An empty Mod EN keeps the game's own text for that message. Restart the game to see changes.

## Not covered

Menu labels and the title and game-over screens are pictures this mod leaves as they are on the US disc.

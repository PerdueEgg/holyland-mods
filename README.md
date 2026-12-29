# King's Field IV mods for Holyland

Mods for [Holyland](https://github.com/Voicedrew11/holyland), the native PC port of King's Field: The Ancient City
(King's Field IV).

| Mod | What it does |
| --- | --- |
| [Retranslation](mods/kf4-retranslation) | A new English translation from the Japanese release: every message, description and line of dialogue, the item and spell names, and the signs and inscriptions as sharp new pictures. Four toggles (Translation, Character Names, Item and Spell Names, Enemies and Terms) to mix it with the US text; with all off, the US text with its typos and clear errors fixed. A draft, mostly written with AI: [a translator or writer is wanted](mods/kf4-retranslation#a-draft-a-translator-or-writer-wanted). |
| [Sharper Signs](mods/kf4-signs) | The US signs, gravestones and inscriptions redrawn four times as fine, for higher resolutions. |
| [Journal](mods/kf4-journal) | A Journal on B: a bestiary with each enemy's model, stats, offense, defense and drops; the people you have met and their words; and the lore pages. Follows Holyland's Arachnophobia mode. |
| [Modern Menus](mods/kf4-modern-menus) | All of the game's menus remade in the style of Dark Souls and Elden Ring: a new main menu, and Equipment, Status, Items, Magic and Arrange pages. Goes with the Journal. |

## Requirements

- **Holyland v0.4.3 or newer** for the Retranslation and the Journal; v0.4.0 or newer for Sharper Signs and Modern
  Menus.
- Your own US disc of King's Field: The Ancient City (SLUS-20318).
- The Retranslation, the Journal and Modern Menus run their own code (plugins), built for 64-bit Windows and Linux.

## Installing

1. Download the mods from the [Releases](https://github.com/PerdueEgg/holyland-mods/releases) page: each mod as its
   own `.hlmod` file, or all of them in one zip.
2. Either drop a `.hlmod` file on Holyland's window and choose **Install**, or copy the mod folders from the zip's
   `mods` folder into Holyland's mods folder (all of them or only the ones you want):
   - Windows: `%APPDATA%\darker-reality\mods\`
   - Linux: `~/.local/share/darker-reality/mods/`
3. Each mod is listed in the player menu (F1) under **Mods**, where you can turn it on or off and change its settings.
   Sharper Signs starts on. The Retranslation, the Journal and Modern Menus run their own code, so they start off
   when copied in: turn them on, then restart Holyland. The Retranslation's toggles are its settings there; a change
   applies at the next start.

The mods work alone or together:

- **Modern Menus and the Journal**: Modern Menus' main menu opens the Journal from its Journal line, and the Journal is
  styled to match. Without the Journal mod that line opens the game's own Journal screen. The Journal also works on its own, on its own key, for
  anyone who only wants the bestiary.
- **The Retranslation**: Modern Menus shows the names as its toggles have them, and the Journal's creature names and
  descriptions follow its Character Names and Enemies and Terms toggles. With both the Retranslation and Sharper
  Signs on, each sign the Retranslation's toggles change shows the Retranslation's picture, and the rest Sharper
  Signs' US pictures.

To update, drop the new `.hlmod` files on Holyland's window and choose **Update**: each takes the old folder's place
at the next start. When copying folders by hand, delete the old folder first (the Retranslation 1.0's `text.json`,
`files` and `signs` would otherwise be read). Holyland keeps your settings, and the Journal and Modern Menus keep
their progress and records with each save.

## Building and editing

Each mod's folder holds what it is made from, and its README explains how to change it:

- the Retranslation's workbook (`KF4_retranslation.ods`) and `build_text.py`, which builds its text for every mix of
  its toggles (with `toggles.py`, the names each toggle swaps);
- the Journal's workbook (`KF4_bestiary.ods`), `build_journal.py` and `build_offense.py`, which build its entries;
- the plugins' source (`src/` in the Retranslation, the Journal and Modern Menus), built with Holyland: configure Holyland with
  `-DKF4_MODS_SRC=<this repository's mods folder>` and build the `holyland_mods` target (Holyland's
  `docs/port/MODDING.md`);
- the sign pictures' generator, in [tools/signs](tools/signs), with `build_signs.py` for the Retranslation's
  pictures for each mix of its toggles.

The scripts need Python 3.8 or newer.

## License

The mods are released under the MIT License (see [LICENSE](LICENSE)). King's Field is copyrighted by FromSoftware.
Holyland and these mods need your own copy of the game; no disc images or game files are included.

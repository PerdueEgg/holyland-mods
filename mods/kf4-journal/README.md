# King's Field IV Journal (Holyland mod)

A Journal for the [Holyland](https://github.com/Voicedrew11/holyland) PC port of King's Field: The Ancient City.
Press **B** in play to open it (rebindable on the Key Bindings page); B, Esc or the controller's Circle closes it.

It works on its own. With the [Modern Menus](../kf4-modern-menus) mod, it is also the main menu's Journal: opened
from there, Esc (Circle) goes back to the main menu, while B or Start closes it.

The HUD is hidden while it is open, as in the game's own menu. It is laid out as the Modern Menus' pages, over the world, dimmed and held: the title and
its three tabs (Q and E, or the shoulder buttons), the list on the left, the entry's model in a box of the game's
wisps of ice with its words under it, and on the right, in the same frame, its numbers (the Bestiary) or the words
you have heard (the Recollection). The completion is at the foot.

- **Bestiary**: every enemy, in the order you are likely to meet them, each with its model turning in the window.
  An enemy shows as "???" until one of you lands a blow on the other; then its name and model. Kill one to learn the
  rest: its description, life, experience, gold, offense, defense and kill count. Each drop shows once it has
  dropped. **Offense** lists the damage types the enemy attacks with and the most it deals of each, over all its
  attacks and spells, before your defense takes its share. With Holyland's **Arachnophobia** mode on (F1,
  Graphics), the spiders' entries show Holyland's puppy in place of the spider, as the game does.
- **Recollection**: the people you have met, with their models, descriptions and the words you have heard.
- **Chronicle**: the lore pages, one entry a subject, each part filled in as you read it.

**Controls:** the arrows (W and S), the d-pad or the left stick go through the list, Page Up and Page Down (L2 and R2)
ten entries at a time; Left and Right (A and D) turn the model, as dragging it with the mouse does; the right stick
(I and K on the keyboard) scrolls words too long for their room.

Progress is kept with each save. "Show Everything" (F1, Mods, under Journal) shows every entry as if found,
without changing your saves.

The names come from Prima's official strategy guide. With the [kf4-retranslation](../kf4-retranslation) mod on,
they follow the retranslation instead.

## Install

1. Put this folder in Holyland's mods folder (or drop its `.hlmod` file on Holyland's window):
   - Windows: `%APPDATA%\holyland\mods\kf4-journal\`
   - Linux: `~/.local/share/holyland/mods/kf4-journal/`
2. The Journal runs its own code (a plugin), so it starts off: turn it on in the player menu (F1), **Mods**, and
   start Holyland again.

It needs Holyland v0.4.0 or newer.

## What is in it

- `mod.json`: its name, version, settings (Show Everything, Model Tuning Keys), key (B) and plugin.
- `bin/windows-x64/journal.dll`, `bin/linux-x64/journal.so`: the plugin (in the release zip; built from `src/`).
- `res/`: the page (`journal.rml`, `journal.rcss`), and `puppy.png`, Holyland's Arachnophobia picture
  (`game/arachnophobia_puppy.png`), which `tools/make_puppy.py` turns into `src/puppy_picture.h` (Holyland's menu
  draws only pictures a mod makes in code, so it is compiled in).
- `src/`: the plugin's source (C and C++; built with Holyland, see below).
- `journal.json`: the bestiary's list, names and descriptions (built from the workbook; see below).
- `journal_tuning.json`: how each model is framed in the window: size, position, tilt, facing and animation.
- `KF4_bestiary.ods`: the workbook. One row per enemy type in `param/chr.prm`, with a picture of its model; the
  People sheet for the Recollection's models and lighting; the Terms sheet; and a Read me sheet explaining each
  column.
- `build_journal.py`: builds `journal.json` from the workbook.
- `journal_offense.json`: the most each enemy deals of each damage type (the Bestiary's Offense).
- `build_offense.py`: builds `journal_offense.json` from the game's `param/chr.prm` and `param/magic.prm`.

## Tuning the models

How each model sits in its box (size, place, tilt, facing, animation) is `journal_tuning.json`. To change it in the
game, turn on **Model Tuning Keys** (F1, Mods, under Journal), open the Journal and press **T** on an entry: the
words under the model show its tuning, and

- **J L** move it across, **I K** up and down, **- =** size it, **Y H** tilt it (as if looking down on it),
- **[ ]** step through its animations, **G** keeps the facing seen now (no turning; G again to turn it),
- **Delete** puts it back to the defaults; hold **Shift** for small steps. **T** again ends tuning.

Each change is saved as you go to `tuning.json` in the mod's data folder (`<data folder>/mod-data/kf4-journal/`),
read over `journal_tuning.json` while the setting is on. It holds every model's tuning, so when you are done, copy it
over this folder's `journal_tuning.json`; with the setting off the Journal uses `journal_tuning.json` alone.

## Changing the entries

Edit the workbook (the Read me sheet explains each column), save it as .ods, then run

```
python build_journal.py
```

in this folder (Python 3.8 or newer; nothing to install). The game's numbers (life, experience, gold, defense,
drops) are read from the game itself; the workbook's copies are for reference. The Journal's font has no Japanese,
so Name JP is kept in the workbook only.

## The Offense numbers

`journal_offense.json` is built from the game's own data:

```
python build_offense.py <extracted disc>/dat/param journal.json journal_offense.json
```

Each number is the highest strength of that damage type over all the enemy's attacks: its melee attacks, the spells
it casts, and the attacks a few enemies' own code adds (listed in the script, from the decompilation). The strength
is what an attack deals before your defense and stats: the game takes strength² ÷ (strength + 1.3 × your defense of
that type + (your power or magic + 1) ÷ 3). The file can also be edited by hand.

## Building the plugin

The plugin is built with Holyland's own build, which compiles every mod's `src/` in a folder of mods when configured
with `-DKF4_MODS_SRC=<that folder>`, and writes it to `bin/`. Holyland's `docs/port/MODDING.md` explains the API and
the build. The plugin hooks the game's own functions (sightings, kills and drops), draws the models with the game's
model routines, and puts its page in the player menu.

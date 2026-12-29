# Modern Menus (Holyland mod)

All of the menus of King's Field: The Ancient City remade for the [Holyland](https://github.com/Voicedrew11/holyland)
PC port, in the style of Dark Souls and Elden Ring: a main menu in place of the game's own, and Equipment, Status,
Items, Magic and Arrange pages, each the whole screen over the world, held and a little dimmed, with the HUD hidden.

**Goes with the [Journal](../kf4-journal) mod.** The main menu's Journal line opens the Journal mod's page, styled to
match these menus; without that mod it opens the game's own Journal screen. The Journal mod also works on its own,
for anyone who only wants the bestiary.

## Install

1. Put this folder in Holyland's mods folder (or drop its `.hlmod` file on Holyland's window):
   - Windows: `%APPDATA%\holyland\mods\kf4-modern-menus\`
   - Linux: `~/.local/share/holyland/mods/kf4-modern-menus/`
2. It runs its own code (a plugin), so it starts off: turn it on in the player menu (F1), **Mods**, and start
   Holyland again. Turn on the [Journal](../kf4-journal) too for its bestiary and pages.

It needs Holyland v0.4.0 or newer.

## The main menu

The game's menu button opens it in place of the game's menu ("Replace the Game's Menu", on the mod's page under
**Mods**, turns that off), as does the Main Menu key (unbound unless you bind it). Down the left are the game's own
buttons (Item, Magic, Equipment, Status, Journal, Arrange, System), sharp as Holyland draws them, the focused one lit
and pulsing as in the game; on the right your status: level, experience, HP, MP, Physical and Magical, the weapon's
level (the next level and each next point with a bar), gold, condition and equip load.

- Item, Magic, Equipment, Status and Arrange open the pages below; Esc (Circle) on a page goes back to the main menu.
- Journal opens the [Journal](../kf4-journal) mod's page, or the game's own Journal screen without that mod; its Back
  comes back here.
- System opens the game's own System screen straight away: Load Data, Settings, Key Config, Brightness and Quit, as
  before. Its Back comes back here, on System.
- Esc (Circle), Start or Triangle on the main menu closes it.

The pages also have their own keys (Main Menu, Equipment, Items, Magic and Arrange), unbound until you bind them in
the player menu (F1, Mods). On any page, a page's key switches to that page (or closes the menus when you are on it),
and the [Journal](../kf4-journal)'s key opens the Journal, its Back coming back to the page; on the Journal, these
pages' keys work too. Esc closes.

## Equipment

- **Boxes** for what is worn and held, with the game's own pictures of the items: the weapons and the shield; the helm,
  armor, gauntlets and boots; the ring, bracelet and amulet; the magic; the shortcut. With the weapon swap on
  (Gameplay tab: hands) the boxes are its slots: two weapons, two spells and five shortcuts, the one in hand marked
  along its foot, and a shield a two-handed weapon put away shown dimmed.
- **The grid**: choosing a box opens what may go in it (what the game's own equipment screen would list), "None"
  first; what the box has now is marked. Choosing one equips it, as the game's screen does: a bow or a two-handed
  weapon takes the shield off, a shield a two-handed weapon. The weapon in hand is loaded again by the game once the
  page closes.
- **The figure** in the middle wears what is focused: a weapon box shows that weapon in hand, and in the grid the
  focused choice is tried on.
- On the right: the focused item's name; its nine numbers as the game's own screen works them out (attack for a weapon
  or spell, defense for what is worn: Slash, Hit, Stab, Fire, Earth, Wind, Water, Light, Dark), its condition,
  length, weight or MP, and the game's own description of it (a text mod's included). Under it the player's attack and
  defense, HP, MP and equip load; in the grid, with what the focused choice would make them (worked out by the game's
  own Player_RecomputeStats on a copy of the player), lighter going up and redder going down.

- Over the boxes, the focused slot's name; at the title's right, the equip load and weight ratio. A shortcut's item
  shows how many are carried, and in the grid the game's own "E" marks what the box has now. The page makes the game's
  own menu sounds (move, choose, back, refused).

## Status

The character (level, experience and the
next level, HP, MP, Physical and Magical with a bar toward their next point, the weapon's level with a bar toward
the next, gold);
the game's own play time, as its saves show it, and records kept with each save (distance traveled, in meters; enemies killed; hits landed and taken, with their damage; spells cast; items used); offense and defense side
by side; resistance to each ailment; the ailments and timed effects running; and what is
worn does besides its numbers. Most of it is the port's extended stats' reading of the game (port_stats_sample,
which works with them off too); the records are the mod's own (src/records.c), kept in the mod's data folder by the
save's name, and in the game's memory, so a quick load brings back that save's. A save from before the mod has no
records: they start from nothing. A quick load also sets the game's play clock back to the save's time, which
Holyland (up to v0.4.7) lets run on while the save is not played.

## Items and Magic

A grid of what is carried (under the port's own categories: Q and E, or the shoulder
buttons, step through them) or of the spells cast from the menu; in the middle, the focused one large, with how many
are carried or its MP, what using it does (the port's extended stats' words, src/items_text.c) and the game's own
description; on the right, the player and the ailments running. Choosing one closes the page and uses it, or casts
it, as the game's own menu does once it closes (Player_UseItem with game_status.bit6; Player_CastMagic). The
keys, which the game shows on a screen of their own (Square on its Item screen), have a Keys category here; the US disc
left their descriptions in Japanese, so they are given in English. Arrows and keys are not used from here, and a spell needs its MP and a full magic gauge, as in the game's menu.

## Arrange

Everything owned that may be arranged, under the Items page's categories and one for each kind of
equipment, with the game's own orange dot on what the other menus list; choosing one shows or hides it there, as the
game's Arrange screen does (LevelDef.state bit 0; what is hidden is taken off). The categories' tabs, here and on the
Items page, are the game's pictures of a common one of each, small: faint, and in color for the one shown.

## Keys

Arrows (WASD) move, Enter (F) chooses, Space (the game's Square) hides or shows the words over the figure, Esc
(Backspace) goes back or closes, Z and C turn the figure (the Turn Character keys: change them in the player menu's
**Mods**, where the setting **Item Details Under the Boxes** also moves the Equipment page's item details under the
boxes, made smaller, so they never cover the figure). The controller: the d-pad, Cross, Square, Circle, Start; the shoulder buttons turn (on the Items page, they step the categories); the left stick moves as the d-pad does, and the right stick (I and K, or Page Up and Page Down, on the keyboard) scrolls words too long for their room. The mouse: point, click, right-click to go
back, and drag the figure to turn it.

## How the figure is drawn

From the game's own equipment-screen models on the disc (`menu/equip/iNNNN.mod`, posed by `menu/equip/aNNN.mi2`, the
metal's shine from `menu/menu.tmx`), worked out as the game's equipment screen does it, and drawn by the mod on a
thread of its own into a picture the page shows (src/figure.cpp). Nothing of the game's drawing or GS memory is used,
so it is as sharp as the window. Each strip of a model is blended as the game blends it (see-through edges, and the
glows added on top, as on the Moonlight Sword), and the picture is drawn in bands of rows by as many threads as the
processor has cores, less one for the game (one thread on a one- or two-core processor). The pictures of the items (`menu/select2/iNNNN.mod`, spells' `menu/select/mNNNN.mod`)
are read on the same thread.

## Files

- `src/items_text.c`: what using a carried item does, in words (the port's own, brought here).
- `src/records.c`: the records: the game's functions hooked for the hits, kills, spells and items; kept per save.
- `src/state_copy.h`: the copy of them in the game's memory, which a quick save's exact state brings back.
- `src/gear.c`: the game's side: the boxes and grids read, the figure for each, equipping, the world held while open,
  the game's menu button taken for the main menu, and the HUD hidden while a page is open.
- `src/labels.cpp`: the main menu's buttons, the game's word pictures made sharp by Holyland's own redrawing.
- `src/journal_link.cpp`: the Journal's line: the journal mod's page opened through its `kf4_journal_open`.
- `src/figure.cpp`: the figure (the models read, posed and drawn) and the item pictures.
- `src/equipment_ui.cpp`: the page; `res/equipment.rml`, `res/equipment.rcss`: its layout and look.
- `src/plugin.cpp`: what Holyland calls, and what passes between the game's thread and the menus'.

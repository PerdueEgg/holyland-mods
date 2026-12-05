# King's Field IV Sharper Signs (Holyland mod)

The US release's signs, gravestones and inscriptions redrawn four times as fine for the
[Holyland](https://github.com/Voicedrew11/holyland) PC port, so they stay sharp at higher resolutions. The words,
layout and colors are the US pictures'; the lettering is Holyland's Mincho font, and the arrows are redrawn in the
two styles the signs use.

## Install

Put this folder in Holyland's mods folder:

- Windows: `%APPDATA%\holyland\mods\kf4-signs\`
- Linux: `~/.local/share/holyland/mods/kf4-signs/`

It is on from the start; turn it on or off in the player menu (F1), **Mods** (it applies at the next start). It
needs a Holyland with mod support (see the [main page](../../README.md)).

## With the retranslation

Both can be on. When [kf4-retranslation](../kf4-retranslation) is on, each sign it translates shows its own sharper
picture; any sign it leaves alone shows this mod's. The order of the mods doesn't matter.

## What is in it

- `signs/mNNNN.png`: 103 signs at 2048 x 1024. Two signs the US disc left in Japanese (30 and 59) are not included.

The game's own pictures are unchanged: the sharper ones are drawn in their place by Holyland's renderer. They are
made with the generator in [tools/signs](../../tools/signs).

# The sign pictures

How the Retranslation's and Sharper Signs' sign pictures are made: each sign, gravestone and inscription
(`msg/mNNNN.tm2` on the disc) lettered again in Holyland's Mincho font, four times as fine (2048 x 1024), with
the arrows redrawn and every color taken from the original picture's own strokes.

- `make_signs.py`: makes the pictures.
- `signs_data.py`: each sign's text, the Retranslation's and the US release's.
- `arrow_brush.png`, `arrow_plain.png`: the redrawn arrows, for the brush-lettered mine signs and for the rest.
- `tm2_to_png.py`: the game's sign pictures as PNGs, which `make_signs.py` lays out and colors from.

## Running it

You need Python 3 with numpy and Pillow, your own US and Japanese discs (extracted), and two fonts placed beside
`make_signs.py`:

- `HolylandMincho.ttf`, from Holyland's source (`port/ui/res/fonts/`), under the IPA Font License that comes
  with it;
- `DejaVuSerif.ttf`, from the [DejaVu fonts](https://dejavu-fonts.github.io/), for the one character Mincho lacks
  (the tilde).

```
python tm2_to_png.py <US disc>/dat/msg <Japanese disc>/dat/msg pictures
set KF4_SIGNS_DIR=pictures                  (Linux: export KF4_SIGNS_DIR=pictures)
python make_signs.py out                    the Retranslation: out/signs/*.png and out/files/msg/*.tm2
python make_signs.py --us out               Sharper Signs: out/signs/*.png
```

Add sign numbers after the output folder to make only those (`python make_signs.py out 10 11 14`). The
Retranslation's `signs/` and `files/msg/` and Sharper Signs' `signs/` are these outputs.

// The equipment mod's figure (equipment.h): the player in what they wear, drawn by the mod itself into a picture for
// the page, from the game's equipment screen's own models: menu/equip/iNNNN.mod (each piece's parts and texture),
// posed by menu/equip/aNNN.mi2 (the stance's skeleton and its breathing), with the shine of metal from menu/menu.tmx.
//
// The game draws these on the PS2 with its own code (PoolNode_Pose, PoolSlot_Draw: ui/menu_draw.c) into the menu's
// own place in GS memory. Here the same parts are posed the same way and drawn on the CPU at the page's own size, so
// nothing of the game's drawing or GS memory is touched and the figure is as sharp as the window:
// - each part's first points (and normals) follow its parent's bone, the rest its own (the skinning of PoolSlot_Draw);
// - the colours are the parts' own (no lights), times the texture where a strip has one (GS modulate);
// - a second pass adds the shine: a sphere map looked up by the normal, drawn as the GS's (Cd * As) + Cs.
// On the menus' thread; the disc is read through the port (port_disc_*), so a mod's replaced files are used.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "equipment.h"

namespace figure {

// A picture: premultiplied RGBA, rows top first, see-through round the figure
struct Image {
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

// (the worker's) The figure of `spec` at `frame` of its stance (frames go round), turned by `yaw` (radians; 0 faces the viewer),
// drawn into a width x height picture. false (and `out` see-through) when its files could not be read.
bool draw(const EqFigureSpec &spec, int frame, float yaw, int width, int height, Image &out);

// How many frames the stance `motion` has (menu/equip/aNNN.mi2); 1 when it cannot be read
int frame_count(int motion);

// The figure drawn on a thread of its own, so that the menus and the game never wait for it (a picture takes some tens
// of milliseconds): the page says each picture what it wants drawn, and shows the newest picture done. draw and
// frame_count are then the worker's alone.
void want(const EqFigureSpec &spec, int frame, float yaw, int width, int height);
// The newest picture done and its number (higher with each new one); nullptr before the first
std::shared_ptr<const Image> newest(uint64_t *number);
void stop(); // (Holyland closing: the worker ends)

// The game's own picture of an item or spell (EQ_PICTURE_*: menu/select2/iNNNN.mod's, menu/select/mNNNN.mod's: 256 x
// 128, shown square), read on the worker: nullptr until it has been read (asked for by this call), and when it cannot be
const Image *picture(int code);

// (labels.cpp, the worker's) One of the game's menu buttons (EQ_PICTURE_LABEL: menu/menu.tmx's word pictures), made
// finer as Holyland draws them; `lit` as the game draws the one the cursor is on. nullptr when it cannot be read
std::unique_ptr<Image> read_label(int block, bool lit);

} // namespace figure

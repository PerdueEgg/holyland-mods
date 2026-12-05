// The game's menu buttons (figure.hpp's read_label): menu/menu.tmx's word pictures of the main and System menus
// ("Item", "Magic", ... "System": a word on a blue glow, 256 x 64), made four times as fine by Holyland's own redrawing
// of them (port/gs/shared/text_pictures.h: what its renderer draws in the game's own menu), when the picture is the
// disc's; as the disc has it otherwise (a mod's replaced menu.tmx).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

#include "figure.hpp"

extern "C" {
#include "port/platform.h"
}

// (Holyland's: port/gs/shared/text_pictures.h)
namespace pcr {
std::vector<uint32_t> redrawn_text_picture(size_t picture, std::span<const uint32_t> colours, uint32_t width,
                                           uint32_t height);
}

namespace figure {
namespace {

using Bytes = std::vector<uint8_t>;

constexpr uint32_t WIDTH = 256, HEIGHT = 64, FINER = 4;

// The disc's word pictures Holyland redraws (text_pictures_data.h's pictures[]: its number there, and the FNV-1a of
// the picture's indices, which tells the disc's picture from another)
struct Known {
    int block;
    size_t picture;
    uint64_t hash;
};
const Known known[] = {
    {15, 1, 0x71a1b52f20601caaull},  {16, 2, 0xcbb6927204b8698eull},  {17, 3, 0x7763bb231bd9d7a6ull},
    {18, 4, 0x7bad9e0420ba7cdbull},  {24, 10, 0x4ab695447fa1e184ull}, {26, 12, 0x0fccdbf704d5993full},
    {27, 13, 0x3183c7960d490e02ull}, {28, 14, 0x04724fa0da3856e5ull}, {29, 15, 0xadcb47ab4ce1b26dull},
    {31, 17, 0xec44cc40ef8e888eull}, {32, 18, 0xb00d49c03ec8a9a0ull}, {33, 19, 0xe4027e72810451ddull},
};

uint32_t u32(const Bytes &b, size_t at) {
    uint32_t v = 0;
    if (at + 4 <= b.size()) {
        std::memcpy(&v, b.data() + at, 4);
    }
    return v;
}

// menu/menu.tmx, read once (the worker's alone)
const Bytes &tmx() {
    static Bytes bytes;
    static bool read;
    if (!read) {
        read = true;
        uint32_t lsn = 0, size = 0;
        if (port_disc_find_member("menu/menu.tmx", &lsn, &size) && size > 0 && size <= (8u << 20)) {
            uint32_t sectors = (size + DISC_SECTOR_SIZE - 1) / DISC_SECTOR_SIZE;
            bytes.resize(size_t(sectors) * DISC_SECTOR_SIZE);
            if (port_disc_read(lsn, sectors, bytes.data())) {
                bytes.resize(size);
            } else {
                bytes.clear();
            }
        }
    }
    return bytes;
}

// A 256-entry CLUT is kept with entries 8-15 and 16-23 of every 32 swapped: the colour of index i
size_t clut_slot(size_t index) {
    return (index & ~size_t(0x18)) | (index & 0x08) << 1 | (index & 0x10) >> 1;
}

} // namespace

std::unique_ptr<Image> read_label(int block, bool lit) {
    const Bytes &b = tmx();
    if (b.size() < 16 || block < 0 || uint32_t(block) >= u32(b, 4)) {
        return nullptr;
    }
    size_t at = u32(b, 16 + 16 * size_t(block));
    uint64_t tex0 = uint64_t(u32(b, at + 16)) | uint64_t(u32(b, at + 20)) << 32;
    uint32_t psm = uint32_t(tex0 >> 20 & 0x3F), width = 1u << (tex0 >> 26 & 0xF), height = 1u << (tex0 >> 30 & 0xF);
    size_t pixels = size_t(WIDTH) * HEIGHT;
    if (psm != 0x13 || width != WIDTH || height != HEIGHT || at + 32 + pixels + 1024 > b.size()) {
        return nullptr;
    }
    const uint8_t *indices = b.data() + at + 32, *clut = indices + pixels;
    std::vector<uint32_t> colours(pixels);
    uint64_t hash = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < pixels; i++) {
        std::memcpy(&colours[i], clut + clut_slot(indices[i]) * 4, 4); // (R, G, B, alpha 0..0x80)
        hash = (hash ^ indices[i]) * 0x100000001b3ull;
    }
    uint32_t w = WIDTH, h = HEIGHT;
    for (const Known &k : known) {
        if (k.block == block && k.hash == hash) {
            std::vector<uint32_t> finer = pcr::redrawn_text_picture(k.picture, colours, WIDTH, HEIGHT);
            if (finer.size() == pixels * FINER * FINER) {
                colours = std::move(finer);
                w = WIDTH * FINER, h = HEIGHT * FINER;
            }
            break;
        }
    }
    // drawn added to what is under it, as the game draws its menu's buttons (premultiplied, alpha 0); the one the
    // cursor is on as the game's MenuSprite_PulseYellow colours it: red and green doubled, blue 120 of 128
    auto image = std::make_unique<Image>();
    image->width = int(w);
    image->height = int(h);
    image->rgba.resize(size_t(w) * h * 4);
    for (size_t i = 0; i < colours.size(); i++) {
        uint32_t c = colours[i];
        uint32_t alpha = std::min(255u, (c >> 24 & 0xFF) * 2);
        uint32_t rgb[3] = {c & 0xFF, c >> 8 & 0xFF, c >> 16 & 0xFF};
        if (lit) {
            rgb[0] = std::min(255u, rgb[0] * 255 / 128);
            rgb[1] = std::min(255u, rgb[1] * 255 / 128);
            rgb[2] = rgb[2] * 120 / 128;
        }
        for (int ch = 0; ch < 3; ch++) {
            image->rgba[i * 4 + ch] = uint8_t((rgb[ch] * alpha + 127) / 255);
        }
        image->rgba[i * 4 + 3] = 0;
    }
    return image;
}

} // namespace figure

// The equipment mod's figure: figure.hpp.
#include "figure.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

extern "C" {
#include "port/platform.h"
}

namespace figure {
namespace {

using Bytes = std::vector<uint8_t>;

template <typename T> T get(const Bytes &b, size_t at) {
    T value{};
    if (at + sizeof(T) <= b.size()) {
        std::memcpy(&value, b.data() + at, sizeof(T));
    }
    return value;
}

// A member of KF4.DAT ("menu/equip/i1001.mod") whole; empty when there is none
Bytes read_member(const char *name) {
    uint32_t lsn = 0, size = 0;
    if (!port_disc_find_member(name, &lsn, &size) || size == 0 || size > (16u << 20)) {
        return {};
    }
    uint32_t sectors = (size + DISC_SECTOR_SIZE - 1) / DISC_SECTOR_SIZE;
    Bytes bytes(size_t(sectors) * DISC_SECTOR_SIZE);
    if (!port_disc_read(lsn, sectors, bytes.data())) {
        return {};
    }
    bytes.resize(size);
    return bytes;
}

// ---- Textures --------------------------------------------------------------------------------------------------------
// RGBA as the GS has it: alpha 0..0x80 meaning 0..1
struct Texture {
    int width = 0, height = 0;
    std::vector<uint8_t> texels;

    // bilinear, repeating (the GS's REPEAT, with TEX1's linear filters), s and t from 0 to 1 over the texture
    void sample(float s, float t, float out[4]) const {
        float u = s * float(width) - 0.5f, v = t * float(height) - 0.5f;
        float fu = std::floor(u), fv = std::floor(v);
        float au = u - fu, av = v - fv;
        int x0 = int(fu) & (width - 1), y0 = int(fv) & (height - 1);
        int x1 = (x0 + 1) & (width - 1), y1 = (y0 + 1) & (height - 1);
        const uint8_t *p00 = &texels[(size_t(y0) * width + x0) * 4], *p01 = &texels[(size_t(y0) * width + x1) * 4];
        const uint8_t *p10 = &texels[(size_t(y1) * width + x0) * 4], *p11 = &texels[(size_t(y1) * width + x1) * 4];
        for (int c = 0; c < 4; c++) {
            float top = float(p00[c]) + (float(p01[c]) - float(p00[c])) * au;
            float bottom = float(p10[c]) + (float(p11[c]) - float(p10[c])) * au;
            out[c] = top + (bottom - top) * av;
        }
    }
};

// A 256-entry CLUT is stored in GS memory with entries 8-15 and 16-23 of every 32 swapped
size_t clut8_slot(size_t index) {
    return (index & ~size_t(0x18)) | (index & 0x08) << 1 | (index & 0x10) >> 1;
}

// A texture file's image at `at` (a 32-byte header: the image's bytes at 4, GS TEX0 at 16; the image; its CLUT), as
// the equipment models and menu.tmx have them: 8 or 4 bits a pixel with a 32-bit CLUT, or 32 bits a pixel
bool decode_texture(const Bytes &b, size_t at, Texture &out) {
    uint32_t image_size = get<uint32_t>(b, at + 4);
    uint64_t tex0 = get<uint64_t>(b, at + 16);
    int psm = int(tex0 >> 20 & 0x3F);
    int width = 1 << (tex0 >> 26 & 0xF), height = 1 << (tex0 >> 30 & 0xF);
    size_t image = at + 0x20, clut = image + image_size, n = size_t(width) * size_t(height);
    if (width > 1024 || height > 1024) {
        return false;
    }
    out.width = width;
    out.height = height;
    out.texels.assign(n * 4, 0);
    if (psm == 0x13 && image_size >= n && clut + 1024 <= b.size()) { // PSMT8
        for (size_t i = 0; i < n; i++) {
            std::memcpy(&out.texels[i * 4], &b[clut + clut8_slot(b[image + i]) * 4], 4);
        }
    } else if (psm == 0x14 && image_size >= n / 2 && clut + 64 <= b.size()) { // PSMT4
        for (size_t i = 0; i < n; i++) {
            std::memcpy(&out.texels[i * 4], &b[clut + ((b[image + i / 2] >> (i & 1) * 4) & 0xF) * 4], 4);
        }
    } else if (psm == 0x00 && image + n * 4 <= b.size()) { // PSMCT32
        std::memcpy(out.texels.data(), &b[image], n * 4);
    } else {
        return false;
    }
    return true;
}

// The shine: the sphere maps the parts' second pass draws (their second TEX0's base pointer), from menu/menu.tmx
constexpr uint32_t shine_pages[] = {0x3140, 0x3180, 0x31C0, 0x3200};
constexpr int SHINES = int(sizeof(shine_pages) / sizeof(shine_pages[0]));
Texture shines[SHINES];
bool shines_read;

void read_shines() {
    shines_read = true;
    Bytes tmx = read_member("menu/menu.tmx");
    uint32_t count = get<uint32_t>(tmx, 4);
    for (uint32_t i = 0; i < count && i < 256; i++) {
        uint32_t at = get<uint32_t>(tmx, 16 + i * 16);
        uint32_t page = uint32_t(get<uint64_t>(tmx, at + 16) & 0x3FFF);
        for (int s = 0; s < SHINES; s++) {
            if (page == shine_pages[s]) {
                decode_texture(tmx, at, shines[s]);
            }
        }
    }
}

int shine_of(uint64_t tex0) {
    uint32_t page = uint32_t(tex0 & 0x3FFF);
    for (int s = 0; s < SHINES; s++) {
        if (page == shine_pages[s] && shines[s].width > 0) {
            return s;
        }
    }
    return -1;
}

// ---- The models -------------------------------------------------------------------------------------------------------
struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
};

struct Vertex {
    uint16_t point, normal;
    float s, t;
    float colour[4]; // r, g, b, a (0x80 one)
};

struct Strip {
    int prim;      // GS PRIM: 3 triangles, 4 a strip, 5 a fan; 0x10 textured
    int shine;     // shines[] of its second pass, -1 none
    int alpha;     // its ALPHA_1 when PRIM's ABE is on: 0x44 (Cs - Cd) * As + Cd, 0x48 Cs * As + Cd (a glow)
    std::vector<Vertex> vertices;
};

struct Part {
    std::vector<Vec4> points, normals;
    std::vector<Strip> strips;
    int parent_points = 0, parent_normals = 0; // the first this many follow the parent's bone
    int parent_index = -1;                     // the parent, as an index into the piece's slot list
};

struct Model {
    std::vector<Part> parts;
    Texture texture;
};

// menu/equip/iNNNN.mod: a 16-byte header (the part file's size and offset, the texture's size and offset), the part file
// (a 16-byte header, 0x50 bytes a part, their strips, points and normals at offsets from the part file's start, and a
// 16-byte record a part ending records_end bytes in), the texture
std::unique_ptr<Model> read_model(int number) {
    char name[40];
    std::snprintf(name, sizeof name, "menu/equip/i%04d.mod", number);
    Bytes b = read_member(name);
    if (b.size() < 0x20) {
        return nullptr;
    }
    auto model = std::make_unique<Model>();
    size_t file = get<uint32_t>(b, 4), texture = get<uint32_t>(b, 12);
    int32_t records_end = get<int32_t>(b, file);
    uint32_t part_count = std::min(get<uint32_t>(b, file + 8), 16u);
    for (uint32_t i = 0; i < part_count; i++) {
        size_t at = file + 0x10 + i * 0x50;
        Part part;
        uint32_t strips = get<uint16_t>(b, at + 0x30), material = get<uint32_t>(b, at + 0x34);
        uint32_t points = get<uint16_t>(b, at + 0x38), point_at = get<uint32_t>(b, at + 0x3C);
        uint32_t normals = get<uint16_t>(b, at + 0x40), normal_at = get<uint32_t>(b, at + 0x44);
        for (uint32_t p = 0; p < points; p++) {
            part.points.push_back(get<Vec4>(b, file + point_at + p * 16));
        }
        for (uint32_t p = 0; p < normals; p++) {
            part.normals.push_back(get<Vec4>(b, file + normal_at + p * 16));
        }
        size_t strip_at = file + material;
        for (uint32_t s = 0; s < strips && strip_at + 0x20 <= b.size(); s++) {
            Strip strip;
            uint32_t count = get<uint16_t>(b, strip_at);
            strip.prim = get<uint16_t>(b, strip_at + 6);
            strip.shine = shine_of(get<uint64_t>(b, strip_at + 16));
            strip.alpha = get<uint16_t>(b, strip_at + 4) & 0xFF;
            for (uint32_t v = 0; v < count; v++) {
                size_t va = strip_at + 0x20 + v * 0x20;
                Vertex vertex;
                vertex.point = get<uint16_t>(b, va);
                vertex.normal = get<uint16_t>(b, va + 2);
                vertex.s = get<float>(b, va + 8);
                vertex.t = get<float>(b, va + 12);
                for (int c = 0; c < 4; c++) {
                    vertex.colour[c] = get<float>(b, va + 16 + c * 4);
                }
                if (vertex.point < points && vertex.normal < std::max(normals, 1u)) {
                    strip.vertices.push_back(vertex);
                }
            }
            strip_at += 0x20 + size_t(count) * 0x20;
            part.strips.push_back(std::move(strip));
        }
        size_t record = file + size_t(records_end) - size_t(part_count - i) * 16;
        int32_t parent_points = get<int32_t>(b, record);
        if (parent_points > 0) {
            part.parent_points = std::min(parent_points, int32_t(points));
            part.parent_normals = std::clamp(get<int32_t>(b, record + 4), 0, int32_t(normals));
            part.parent_index = get<int32_t>(b, record + 8);
        }
        model->parts.push_back(std::move(part));
    }
    decode_texture(b, texture, model->texture);
    return model;
}

std::map<int, std::unique_ptr<Model>> models; // by file number; nullptr: could not be read
std::map<int, Bytes> motions;                 // by stance

const Model *model(int number) {
    auto found = models.find(number);
    if (found == models.end()) {
        found = models.emplace(number, read_model(number)).first;
        if (found->second == nullptr) {
            equipment_log("menu/equip/i%04d.mod could not be read: that piece is left out", number);
        }
    }
    return found->second.get();
}

const Bytes &motion(int index) {
    auto found = motions.find(index);
    if (found == motions.end()) {
        char name[40];
        std::snprintf(name, sizeof name, "menu/equip/a%03d.mi2", index);
        found = motions.emplace(index, read_member(name)).first;
        if (found->second.empty()) {
            equipment_log("%s could not be read", name);
        }
    }
    return found->second;
}

// ---- Posing (PoolNode_Pose) --------------------------------------------------------------------------------------------
struct M4 {
    float m[4][4]; // [row][column]; points are columns
};

M4 identity() {
    M4 r{};
    for (int i = 0; i < 4; i++) {
        r.m[i][i] = 1.0f;
    }
    return r;
}

M4 operator*(const M4 &a, const M4 &b) {
    M4 r{};
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] + a.m[i][3] * b.m[3][j];
        }
    }
    return r;
}

M4 rotate(int axis, float angle) {
    M4 r = identity();
    float c = std::cos(angle), s = std::sin(angle);
    int a = (axis + 1) % 3, b = (axis + 2) % 3; // x: y z, y: z x, z: x y
    r.m[a][a] = c;
    r.m[a][b] = -s;
    r.m[b][a] = s;
    r.m[b][b] = c;
    return r;
}

float wrap(float angle) { // (the game's WRAP_ANGLE)
    return angle - float(int(angle / 3.1415927f)) * 6.2831855f;
}

// PoolNode_BlendKeys: a Hermite curve from `a` to `b` with the tangents `ta` (leaving a) and `tb` (arriving at b)
Vec4 hermite(const Vec4 &a, const Vec4 &b, const Vec4 &ta, const Vec4 &tb, float t) {
    float t2 = t * t, t3 = t2 * t;
    float w0 = 2 * t3 - 3 * t2 + 1, w1 = -2 * t3 + 3 * t2, w2 = t3 - 2 * t2 + t, w3 = t3 - t2;
    return {w0 * a.x + w1 * b.x + w2 * ta.x + w3 * tb.x, w0 * a.y + w1 * b.y + w2 * ta.y + w3 * tb.y,
            w0 * a.z + w1 * b.z + w2 * ta.z + w3 * tb.z, 0};
}

constexpr int SLOTS = 24;

// A node of the stance's skeleton (0x40 bytes: its key count at 0, its slot at 4, its keys, child and sibling as
// offsets from the file's start at 0x30, 0x38 and 0x3C) posed at `frame` into its slot, then its child and siblings
void pose(const Bytes &m, uint32_t node, M4 *slots, const M4 &parent, int frame, int depth) {
    if (node == 0 || node + 0x40 > m.size() || depth > 64) {
        return;
    }
    uint32_t key_count = get<uint16_t>(m, node), slot = get<uint16_t>(m, node + 4);
    uint32_t keys = get<uint32_t>(m, node + 0x30), child = get<uint32_t>(m, node + 0x38);
    uint32_t sibling = get<uint32_t>(m, node + 0x3C);
    M4 local = identity();
    if (keys != 0 && key_count > 0) {
        // the key the frame is in (0x80 bytes a key: its frame and length; translation, rotation and scale with the
        // tangents arriving and leaving), and the next; past the last, the last
        uint32_t key = keys, next = keys;
        float phase = 0.0f;
        for (uint32_t k = 0;; k++) {
            key = keys + k * 0x80;
            int start = get<uint16_t>(m, key), length = get<uint16_t>(m, key + 2);
            if (frame < start + length) {
                phase = length > 0 ? float(frame - start) / float(length) : 0.0f;
                next = key + 0x80;
                break;
            }
            if (k + 1 >= key_count) {
                next = key;
                break;
            }
        }
        Vec4 rotation = hermite(get<Vec4>(m, key + 0x40), get<Vec4>(m, next + 0x40), get<Vec4>(m, key + 0x60),
                                get<Vec4>(m, next + 0x50), phase);
        Vec4 translation = hermite(get<Vec4>(m, key + 0x10), get<Vec4>(m, next + 0x10), get<Vec4>(m, key + 0x30),
                                   get<Vec4>(m, next + 0x20), phase);
        Vec4 a = get<Vec4>(m, key + 0x70), b = get<Vec4>(m, next + 0x70);
        float scale[3] = {a.x + (b.x - a.x) * phase, a.y + (b.y - a.y) * phase, a.z + (b.z - a.z) * phase};
        local = rotate(1, wrap(rotation.y)) * rotate(2, wrap(rotation.z)) * rotate(0, wrap(rotation.x));
        for (int column = 0; column < 3; column++) {
            for (int row = 0; row < 3; row++) {
                local.m[row][column] *= scale[column];
            }
        }
        local.m[0][3] = translation.x;
        local.m[1][3] = translation.y;
        local.m[2][3] = translation.z;
    }
    M4 posed = parent * local;
    if (slot < SLOTS) {
        slots[slot] = posed;
    }
    pose(m, child, slots, posed, frame, depth + 1);
    pose(m, sibling, slots, parent, frame, depth + 1);
}

// ---- Drawing -----------------------------------------------------------------------------------------------------------
// Each piece's slots, as PoolSlot_LoadGroup gives them (its parts in order); loaded in the game's order, so a weapon of
// two parts (a bow) takes the shield's slot
const std::vector<int> piece_slots[EQF_COUNT] = {
    {15, 20},                    // EQF_WEAPON
    {20},                        // EQF_SHIELD
    {9, 10},                     // EQF_HELM
    {7, 8, 11, 16},              // EQF_ARMOR
    {17, 18, 19, 12, 13, 14},    // EQF_GAUNTLET
    {0, 1, 2, 3, 4, 5, 6},       // EQF_BOOT
};
const int load_order[EQF_COUNT] = {EQF_SHIELD, EQF_WEAPON, EQF_ARMOR, EQF_HELM, EQF_GAUNTLET, EQF_BOOT};

struct SlotPart {
    const Model *model = nullptr;
    const Part *part = nullptr;
    int parent_slot = -1;
};

// A point on the picture: x, y in pixels, 1/depth, and what is shaded across it (over depth, for perspective)
struct ScreenVertex {
    float x, y, inv;
    float a[8]; // s, t, r, g, b, shine s, shine t, a (each times inv)
};

struct Target {
    int width, height;
    std::vector<float> depth;   // 1/depth: larger is nearer (0 nothing)
    std::vector<uint8_t> rgb;   // premultiplied by cover
    std::vector<float> cover;   // how much is drawn there, 0..1 (less than 1 only where a see-through strip is)
};

// How a strip is drawn: as the game's menu sends it (each strip with its own ALPHA_1, and a second pass with the
// shine), with the picture premultiplied (rgb, and cover: how much of what is behind the figure is hidden).
//   opaque (no ABE): the colour, written to the depth
//   0x44: (Cs - Cd) * As + Cd, As the texture's alpha times the points' (see-through: a cloth's edge)
//   0x48: Cs * As + Cd, added to what is there (a glow, the Moonlight Sword's)
// The shine's pass is Cd * As + Cs with its texture's colour and alpha (on what is behind too: cover with it).
// Blended strips test the depth and do not write it, and are drawn after everything opaque.
enum Blend { OPAQUE = 0, OVER = 0x44, ADD = 0x48 };

// (only the rows from `top` to `foot`, inclusive: the band of the picture one thread draws)
void triangle(Target &target, const ScreenVertex &v0, const ScreenVertex &v1, const ScreenVertex &v2,
              const Texture *texture, const Texture *shine, int blend, int top, int foot) {
    float area = (v1.x - v0.x) * (v2.y - v0.y) - (v1.y - v0.y) * (v2.x - v0.x);
    if (std::fabs(area) < 1e-6f) {
        return;
    }
    int x0 = std::max(0, int(std::floor(std::min({v0.x, v1.x, v2.x}))));
    int x1 = std::min(target.width - 1, int(std::ceil(std::max({v0.x, v1.x, v2.x}))));
    int y0 = std::max(top, int(std::floor(std::min({v0.y, v1.y, v2.y}))));
    int y1 = std::min(foot, int(std::ceil(std::max({v0.y, v1.y, v2.y}))));
    if (x0 > x1 || y0 > y1) {
        return;
    }
    float inv_area = 1.0f / area;
    // the weights of v0 and v1 at a pixel, stepped across a row and down the rows
    float e0x = -(v2.y - v1.y) * inv_area, e0y = (v2.x - v1.x) * inv_area;
    float e1x = -(v0.y - v2.y) * inv_area, e1y = (v0.x - v2.x) * inv_area;
    float px0 = float(x0) + 0.5f, py0 = float(y0) + 0.5f;
    float row0 = ((v1.x - px0) * (v2.y - py0) - (v1.y - py0) * (v2.x - px0)) * inv_area;
    float row1 = ((v2.x - px0) * (v0.y - py0) - (v2.y - py0) * (v0.x - px0)) * inv_area;
    // attributes as planes in the weights: value = base + w0 * d0 + w1 * d1
    float d_inv0 = v0.inv - v2.inv, d_inv1 = v1.inv - v2.inv;
    float base[8], d0[8], d1[8];
    for (int i = 0; i < 8; i++) {
        base[i] = v2.a[i];
        d0[i] = v0.a[i] - v2.a[i];
        d1[i] = v1.a[i] - v2.a[i];
    }
    for (int y = y0; y <= y1; y++, row0 += e0y, row1 += e1y) {
        float w0 = row0, w1 = row1;
        size_t at = size_t(y) * target.width + x0;
        for (int x = x0; x <= x1; x++, w0 += e0x, w1 += e1x, at++) {
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) {
                continue;
            }
            float inv = v2.inv + w0 * d_inv0 + w1 * d_inv1;
            if (inv <= target.depth[at]) {
                continue;
            }
            float depth = 1.0f / inv;
            float a[8];
            for (int i = 0; i < 8; i++) {
                a[i] = (base[i] + w0 * d0[i] + w1 * d1[i]) * depth;
            }
            float colour[3] = {a[2], a[3], a[4]};
            float alpha = a[7] * (1.0f / 128.0f);
            if (texture != nullptr) { // modulate: texture times colour, 0x80 being one
                float texel[4];
                texture->sample(a[0], a[1], texel);
                for (int c = 0; c < 3; c++) {
                    colour[c] = texel[c] * colour[c] * (1.0f / 128.0f);
                }
                alpha *= texel[3] * (1.0f / 128.0f);
            }
            alpha = std::clamp(alpha, 0.0f, 1.0f);
            uint8_t *rgb = &target.rgb[at * 3];
            if (blend == OPAQUE) {
                target.depth[at] = inv;
                target.cover[at] = 1.0f;
                for (int c = 0; c < 3; c++) {
                    rgb[c] = uint8_t(std::clamp(colour[c], 0.0f, 255.0f));
                }
            } else if (blend == ADD) {
                for (int c = 0; c < 3; c++) {
                    float now = float(rgb[c]) + std::clamp(colour[c], 0.0f, 255.0f) * alpha;
                    rgb[c] = uint8_t(std::clamp(now + 0.5f, 0.0f, 255.0f));
                }
            } else if (alpha > 0.0f) {
                float keep = 1.0f - alpha;
                target.cover[at] = alpha + target.cover[at] * keep;
                for (int c = 0; c < 3; c++) {
                    float now = std::clamp(colour[c], 0.0f, 255.0f) * alpha + float(rgb[c]) * keep;
                    rgb[c] = uint8_t(std::clamp(now + 0.5f, 0.0f, 255.0f));
                }
            }
            if (shine != nullptr) { // Cd * As + Cs
                float texel[4];
                shine->sample(a[5], a[6], texel);
                float as = std::clamp(texel[3] * (1.0f / 128.0f), 0.0f, 2.0f);
                for (int c = 0; c < 3; c++) {
                    float now = float(rgb[c]) * as + texel[c];
                    rgb[c] = uint8_t(std::clamp(now + 0.5f, 0.0f, 255.0f));
                }
                if (as < 1.0f) { // (what is behind is darkened by it too)
                    target.cover[at] = 1.0f - (1.0f - target.cover[at]) * as;
                }
            }
        }
    }
}

// The camera: the figure (about 180 units tall, its feet at 0 and its head up at -180, y down as the game has it) seen
// from in front, from `DISTANCE` away, `VIEW` units of it from top to bottom (with room round it: a long weapon in frame)
constexpr float DISTANCE = 1100.0f, VIEW = 228.0f, MIDDLE_Y = -89.0f;

} // namespace

int frame_count(int index) {
    const Bytes &m = motion(index);
    return std::max(1, int(get<uint32_t>(m, 12)));
}

// How many threads draw the figure: the processor's cores less one (for the game), from 1 (an old one-core processor:
// all drawn by the worker, as before) to 8
int band_count() {
    static const int count = [] {
        unsigned cores = std::thread::hardware_concurrency(); // (0: not known)
        return int(std::clamp(cores > 1 ? cores - 1 : 1u, 1u, 8u));
    }();
    return count;
}

bool draw(const EqFigureSpec &spec, int frame, float yaw, int width, int height, Image &out) {
    auto started = std::chrono::steady_clock::now();
    out.width = std::max(width, 1);
    out.height = std::max(height, 1);
    out.rgba.assign(size_t(out.width) * out.height * 4, 0);
    if (!shines_read) {
        read_shines();
    }
    const Bytes &m = motion(spec.motion);
    if (m.empty()) {
        return false;
    }
    M4 slots[SLOTS];
    for (M4 &s : slots) {
        s = identity();
    }
    frame %= std::max(1, int(get<uint32_t>(m, 12)));
    pose(m, 0x10, slots, rotate(1, yaw), frame, 0);

    // the parts in their slots, as the game loads them
    SlotPart parts[SLOTS];
    for (int piece : load_order) {
        const Model *model = figure::model(spec.files[piece]);
        if (model == nullptr) {
            continue;
        }
        const std::vector<int> &list = piece_slots[piece];
        for (size_t i = 0; i < model->parts.size() && i < list.size(); i++) {
            const Part &part = model->parts[i];
            SlotPart &sp = parts[list[i]];
            sp.model = model;
            sp.part = &part;
            sp.parent_slot = part.parent_points > 0 && part.parent_index >= 0 && size_t(part.parent_index) < list.size()
                                 ? list[part.parent_index]
                                 : -1;
        }
    }
    // (pool_slot_drawers: all of slots 0 to 20, or without the shield's 20, the weapon's 15, or both)
    bool left_out[SLOTS] = {};
    left_out[20] = spec.drawer == 1 || spec.drawer == 3;
    left_out[15] = spec.drawer == 2 || spec.drawer == 3;
    for (int s = 21; s < SLOTS; s++) {
        left_out[s] = true; // (the ring, bracelet and amulet: shown apart, not on the figure)
    }

    // drawn twice the size, then halved: smooth edges
    int scale = (size_t(out.width) * out.height <= 1200000) ? 2 : 1;
    Target target{out.width * scale, out.height * scale, {}, {}};
    target.depth.assign(size_t(target.width) * target.height, 0.0f);
    target.rgb.assign(size_t(target.width) * target.height * 3, 0);
    target.cover.assign(size_t(target.width) * target.height, 0.0f);
    float focal = float(target.height) / VIEW * DISTANCE;
    float centre_x = float(target.width) * 0.5f, centre_y = float(target.height) * 0.5f;

    std::vector<ScreenVertex> points;
    std::vector<Vec4> normals;
    struct Deferred {
        ScreenVertex v0, v1, v2;
        const Texture *texture, *shine;
        int blend;
    };
    std::vector<Deferred> opaque;      // the triangles, gathered, then drawn in bands of rows at once (draw_bands)
    std::vector<Deferred> see_through; // the see-through strips' triangles, drawn last
    for (int s = 0; s < SLOTS; s++) {
        const SlotPart &sp = parts[s];
        if (sp.part == nullptr || left_out[s]) {
            continue;
        }
        const Part &part = *sp.part;
        const M4 &own = slots[s];
        const M4 &parent = sp.parent_slot >= 0 ? slots[sp.parent_slot] : own;
        points.resize(part.points.size());
        for (size_t i = 0; i < part.points.size(); i++) {
            const M4 &bone = int(i) < part.parent_points ? parent : own;
            const Vec4 &p = part.points[i];
            float wx = bone.m[0][0] * p.x + bone.m[0][1] * p.y + bone.m[0][2] * p.z + bone.m[0][3] * p.w;
            float wy = bone.m[1][0] * p.x + bone.m[1][1] * p.y + bone.m[1][2] * p.z + bone.m[1][3] * p.w;
            float wz = bone.m[2][0] * p.x + bone.m[2][1] * p.y + bone.m[2][2] * p.z + bone.m[2][3] * p.w;
            float depth = std::max(wz + DISTANCE, 1.0f);
            ScreenVertex &v = points[i];
            v.inv = 1.0f / depth;
            v.x = centre_x + focal * wx * v.inv;
            v.y = centre_y + focal * (wy - MIDDLE_Y) * v.inv;
        }
        normals.resize(part.normals.size());
        for (size_t i = 0; i < part.normals.size(); i++) {
            const M4 &bone = int(i) < part.parent_normals ? parent : own;
            const Vec4 &n = part.normals[i];
            normals[i] = {bone.m[0][0] * n.x + bone.m[0][1] * n.y + bone.m[0][2] * n.z,
                          bone.m[1][0] * n.x + bone.m[1][1] * n.y + bone.m[1][2] * n.z, 0, 0};
        }
        const Texture *texture = sp.model->texture.width > 0 ? &sp.model->texture : nullptr;
        for (const Strip &strip : part.strips) {
            const Texture *strip_texture = (strip.prim & 0x10) ? texture : nullptr;
            const Texture *shine = strip.shine >= 0 ? &shines[strip.shine] : nullptr;
            int blend = (strip.prim & 0x40) == 0 ? OPAQUE : strip.alpha == ADD ? ADD : OVER; // (PRIM's ABE)
            std::vector<ScreenVertex> vs(strip.vertices.size());
            for (size_t i = 0; i < strip.vertices.size(); i++) {
                const Vertex &vertex = strip.vertices[i];
                ScreenVertex v = points[vertex.point];
                const Vec4 &n = vertex.normal < normals.size() ? normals[vertex.normal] : Vec4{};
                float shaded[8] = {vertex.s, vertex.t, vertex.colour[0], vertex.colour[1], vertex.colour[2],
                                   (n.x + 1.0f) * 0.5f, (n.y + 1.0f) * 0.5f, vertex.colour[3]};
                for (int a = 0; a < 8; a++) {
                    v.a[a] = shaded[a] * v.inv;
                }
                vs[i] = v;
            }
            int kind = strip.prim & 7;
            for (size_t i = 0; i + 2 < vs.size(); i += kind == 3 ? 3 : 1) {
                const ScreenVertex &a = kind == 5 ? vs[0] : vs[i];
                if (blend) { // (after everything opaque: what is behind it is there to show through)
                    see_through.push_back({a, vs[i + 1], vs[i + 2], strip_texture, shine, blend});
                } else {
                    opaque.push_back({a, vs[i + 1], vs[i + 2], strip_texture, shine, OPAQUE});
                }
            }
        }
    }
    // each band of rows by its own thread, every triangle in the same order in each: the same picture as drawn by one
    auto band = [&](int top, int foot) {
        for (const Deferred &d : opaque) {
            triangle(target, d.v0, d.v1, d.v2, d.texture, d.shine, d.blend, top, foot);
        }
        for (const Deferred &d : see_through) {
            triangle(target, d.v0, d.v1, d.v2, d.texture, d.shine, d.blend, top, foot);
        }
    };
    int bands = std::min(band_count(), std::max(1, target.height / 64));
    std::vector<std::thread> helpers;
    int rows = (target.height + bands - 1) / bands;
    for (int b = 1; b < bands; b++) {
        int top = b * rows, foot = std::min(target.height, top + rows) - 1;
        if (top > foot) {
            break;
        }
        try {
            helpers.emplace_back(band, top, foot);
        } catch (...) { // (no thread to be had: drawn here)
            band(top, foot);
        }
    }
    band(0, std::min(target.height, rows) - 1);
    for (std::thread &t : helpers) {
        t.join();
    }

    // halved into the picture, premultiplied
    for (int y = 0; y < out.height; y++) {
        for (int x = 0; x < out.width; x++) {
            float sum[3] = {}, covered = 0;
            for (int sy = 0; sy < scale; sy++) {
                for (int sx = 0; sx < scale; sx++) {
                    size_t at = size_t(y * scale + sy) * target.width + size_t(x * scale + sx);
                    covered += target.cover[at];
                    for (int c = 0; c < 3; c++) {
                        sum[c] += target.rgb[at * 3 + c];
                    }
                }
            }
            uint8_t *o = &out.rgba[(size_t(y) * out.width + x) * 4];
            float n = float(scale * scale);
            for (int c = 0; c < 3; c++) {
                o[c] = uint8_t(sum[c] / n + 0.5f);
            }
            o[3] = uint8_t(covered / n * 255.0f + 0.5f);
        }
    }
    static int timings;
    if (timings < 3) { // (the first few, to the log: how long a picture of the figure takes)
        timings++;
        auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        equipment_log("the figure drawn at %dx%d (x%d, %d threads) in %.1f ms", out.width, out.height, scale,
                      std::min(band_count(), std::max(1, target.height / 64)), ms);
    }
    return true;
}

// ---- The worker ---------------------------------------------------------------------------------------------------------
namespace {

struct Wanted {
    EqFigureSpec spec{};
    int frame = 0;
    float yaw = 0.0f;
    int width = 0, height = 0;

    bool operator==(const Wanted &o) const {
        return std::memcmp(&spec, &o.spec, sizeof spec) == 0 && frame == o.frame && yaw == o.yaw &&
               width == o.width && height == o.height;
    }
};

std::mutex lock;
std::condition_variable wake;
std::map<int, std::unique_ptr<Image>> pictures; // read (nullptr: could not be)
std::vector<int> pictures_wanted;
int picture_reading = -1; // the picture the worker is reading now (with the lock released): not asked for again
std::thread worker;
bool quitting;
bool has_wanted;
Wanted wanted, drawn;
std::shared_ptr<const Image> done;
uint64_t done_number;

// A picture of menu/select2 or menu/select (a flat square with its texture: 32 bits a pixel, alpha 0..0x80) as
// premultiplied RGBA
std::unique_ptr<Image> read_picture(int code) {
    if (code >= EQ_PICTURE_LABEL(0) && code < EQ_PICTURE_LABEL(200)) { // (the game's menu buttons: labels.cpp)
        bool lit = code >= EQ_PICTURE_LABEL_LIT(0);
        return read_label(code - (lit ? EQ_PICTURE_LABEL_LIT(0) : EQ_PICTURE_LABEL(0)), lit);
    }
    char name[40];
    bool ghost = (code & EQ_PICTURE_GHOST) != 0;
    code &= ~EQ_PICTURE_GHOST;
    if (code >= EQ_PICTURE_SPELL(0)) {
        std::snprintf(name, sizeof name, "menu/select/m%04d.mod", code - EQ_PICTURE_SPELL(0));
    } else {
        std::snprintf(name, sizeof name, "menu/select2/i%04d.mod", code);
    }
    Bytes b = read_member(name);
    Texture texture;
    if (b.size() < 0x20 || !decode_texture(b, get<uint32_t>(b, 12), texture)) {
        equipment_log("%s could not be read: no picture", name);
        return nullptr;
    }
    auto image = std::make_unique<Image>();
    image->width = texture.width;
    image->height = texture.height;
    image->rgba.resize(texture.texels.size());
    for (size_t i = 0; i < texture.texels.size(); i += 4) {
        uint32_t alpha = std::min(255u, uint32_t(texture.texels[i + 3]) * 2);
        uint8_t rgb[3] = {texture.texels[i], texture.texels[i + 1], texture.texels[i + 2]};
        if (ghost) { // (grey, lightened toward white, and faint)
            float grey = 0.30f * rgb[0] + 0.59f * rgb[1] + 0.11f * rgb[2];
            uint8_t light = uint8_t(std::min(255.0f, 150.0f + grey * 0.4f));
            rgb[0] = rgb[1] = rgb[2] = light;
            alpha = alpha * 22 / 100;
        }
        for (int c = 0; c < 3; c++) {
            image->rgba[i + c] = uint8_t((uint32_t(rgb[c]) * alpha + 127) / 255);
        }
        image->rgba[i + 3] = uint8_t(alpha);
    }
    return image;
}

void work() {
    std::unique_lock<std::mutex> held(lock);
    for (;;) {
        wake.wait(held, [] { return quitting || !pictures_wanted.empty() || (has_wanted && !(wanted == drawn)); });
        if (quitting) {
            return;
        }
        if (!pictures_wanted.empty()) { // (the pictures first: they are quick, and many are wanted at once)
            int code = pictures_wanted.back();
            pictures_wanted.pop_back();
            picture_reading = code;
            held.unlock();
            std::unique_ptr<Image> image = read_picture(code);
            held.lock();
            picture_reading = -1;
            // (once read, a picture is never replaced or freed: the page's textures keep pointers to it)
            pictures.emplace(code, std::move(image));
            continue;
        }
        Wanted now = wanted;
        drawn = now;
        held.unlock();
        auto image = std::make_shared<Image>();
        draw(now.spec, now.frame, now.yaw, now.width, now.height, *image);
        held.lock();
        done = std::move(image);
        done_number++;
    }
}

} // namespace

void want(const EqFigureSpec &spec, int frame, float yaw, int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }
    std::lock_guard<std::mutex> held(lock);
    Wanted next{spec, frame, yaw, std::min(width, 4096), std::min(height, 4096)};
    if (has_wanted && next == wanted) {
        return;
    }
    wanted = next;
    has_wanted = true;
    if (!worker.joinable() && !quitting) {
        worker = std::thread(work);
    }
    wake.notify_one();
}

const Image *picture(int code) {
    if (code < 0) {
        return nullptr;
    }
    std::lock_guard<std::mutex> held(lock);
    auto found = pictures.find(code);
    if (found != pictures.end()) {
        return found->second.get(); // (never changed or freed once read)
    }
    if (code != picture_reading &&
        std::find(pictures_wanted.begin(), pictures_wanted.end(), code) == pictures_wanted.end() && !quitting) {
        pictures_wanted.push_back(code);
        if (!worker.joinable()) {
            worker = std::thread(work);
        }
        wake.notify_one();
    }
    return nullptr;
}

std::shared_ptr<const Image> newest(uint64_t *number) {
    std::lock_guard<std::mutex> held(lock);
    *number = done_number;
    return done;
}

void stop() {
    {
        std::lock_guard<std::mutex> held(lock);
        quitting = true;
    }
    wake.notify_one();
    if (worker.joinable()) {
        worker.join();
    }
}

} // namespace figure

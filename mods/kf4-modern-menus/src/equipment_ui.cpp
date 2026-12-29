// The equipment mod's page, in the player menu's window and look: on the left the boxes of what is worn and held (the
// game's own pictures of the items), in the middle the figure in what is worn (figure.hpp), on the right the focused
// item's name and numbers and the player's. Choosing a box opens the grid of what may go in it, in its place; the
// figure shows the focused choice, and choosing it equips it (gear.c, on the game's thread).
//
// Opened by its key in play (mod.json's "open"). Keys: arrows (WASD) move, Enter, F or Space choose, Esc or Backspace
// go back (or close), the page's key closes; Z and C turn the figure (the game's L1 and R1). The controller: the d-pad,
// Cross, Circle, Start, the shoulder buttons. The mouse: pointing focuses, a click chooses, the right button goes
// back, and dragging the figure turns it.
#include "equipment_ui.hpp"
#include "panel.hpp"
#include "sticks.hpp"

#include <initializer_list>
#include <RmlUi/Core.h>
#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/MeshUtilities.h>
#include <RmlUi/Core/RenderManager.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "figure.hpp"
#include "prompt_glyphs.hpp"

extern "C" {
#include "equipment.h"
#include "port/hands.h"
}

namespace ui {
bool game_menu_art_on_disc(); // (Holyland's player menu: the disc has the game's own menu art)
}

// (plugin.cpp)
bool equipment_gear_copy(EqGear *out);            // the newest the game's thread read
bool equipment_gear_ready();                      // the game's thread has read the gear (any thread)
void equipment_page_set_open(bool open);          // for the game's thread, which holds the world
void equipment_ask_list(int kind, int slot);      // the grid the page wants read (-1 none)
void equipment_equip(int kind, int slot, int value); // done on the game's thread
void equipment_set_focus(int kind, int value, bool compare); // its description, and the player with it
void equipment_sound(int sound);                  // one of the game's menu sounds (EQ_SOUND_*)
void equipment_show_status(bool shown);           // the Status page is showing (the game's thread reads for it)
void equipment_use(int item);                     // an item to use once the page has closed
void equipment_cast_spell(int spell);             // a spell to cast once the page has closed
void equipment_toggle(int item);                  // the Arrange page's: an item shown in the other menus or not
extern "C" int equipment_open_journal(void (*back)(void)); // the journal mod's page (journal_link.cpp)
extern "C" int equipment_journal_key_is(const void *sdl_event); // the journal mod's key (journal_link.cpp)

namespace {

constexpr float FIGURE_FRAMES_PER_SECOND = 30.0f; // (the stance's breathing, at the game's own rate)
constexpr int GRID_COLUMNS = 4;

const char *const kind_names[EQK_COUNT] = {"Weapon", "Shield", "Helm",  "Armor",    "Gauntlets", "Boots", "Ring",
                                           "Bracelet", "Amulet", "Magic", "Shortcut", "Item",      "Spell"};

enum Mode { BOXES, GRID };
enum Tab { TAB_EQUIPMENT, TAB_STATUS, TAB_ITEMS, TAB_MAGIC, TAB_ARRANGE, TAB_MENU, TAB_COUNT };
// (the main menu's is hidden, kept for its height: the right part as tall as on the other pages)
const char *const tab_names[TAB_COUNT] = {"Equipment", "Status", "Items", "Magic", "Arrange", "Menu"};

// The main menu's lines, as the game's: its own buttons (menu/menu.tmx's word pictures, by block) and where each goes
enum MenuGo { GO_PAGE, GO_JOURNAL, GO_SYSTEM };
struct MenuLine {
    int block;
    MenuGo go;
    Tab tab;
};
const MenuLine menu_lines[] = {
    {24, GO_PAGE, TAB_ITEMS},  {27, GO_PAGE, TAB_MAGIC}, {28, GO_PAGE, TAB_EQUIPMENT}, {29, GO_PAGE, TAB_STATUS},
    {31, GO_JOURNAL, TAB_MENU}, {32, GO_PAGE, TAB_ARRANGE}, {33, GO_SYSTEM, TAB_MENU},
};
constexpr int MENU_LINES = int(sizeof menu_lines / sizeof menu_lines[0]);
// the categories of the Items page (the first seven) and of the Arrange page (all), and the game's own picture of a
// common one of each: the tabs, small, in color for the one shown and faint for the others
const char *const category_names[EQ_ARRANGE_CATEGORY_COUNT] = {
    "Consumables", "Wands and Stones", "Keys",      "Special Items", "Maps",    "Arrows",    "Other",    "Weapons",
    "Shields",     "Helms",            "Armor",     "Gauntlets",     "Boots",   "Rings",     "Bracelets", "Amulets"};
// (a negative number: that item's picture, looked up in the game's table: the Idol of Ruin, item 149)
const int category_icons[EQ_ARRANGE_CATEGORY_COUNT] = {6,    75,   58,   -149, 1,    90,   96,   1001,
                                                       2001, 3002, 4001, 5001, 6001, 7001, 8001, 9001};

// A category's picture code: its common item's
int category_icon(int c) {
    int code = category_icons[c];
    if (code < 0) {
        code = equipment_item_picture(-code);
        return code > 0 ? code : 57;
    }
    return code;
}

// The pages with a grid of the game's list (Items, Magic, Arrange), and those of them with categories
bool is_use_page(int tab) {
    return tab == TAB_ITEMS || tab == TAB_MAGIC || tab == TAB_ARRANGE;
}

bool has_categories(int tab) {
    return tab == TAB_ITEMS || tab == TAB_ARRANGE;
}

bool uses_status(int tab) { // (the pages that show the character's status: all of them; the game's thread reads it)
    (void)tab;
    return true;
}

struct Page {
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    bool open = false;
    Mode mode = BOXES;
    Tab tab = TAB_EQUIPMENT;
    int category = EQ_CATEGORY_CONSUMABLES; // the Items page's
    int item_cell = 0, magic_cell = 0;       // the Items and Magic pages' focus (in what they show)
    int arrange_category = EQ_CATEGORY_CONSUMABLES, arrange_cell = 0; // the Arrange page's
    int box = 0;           // the focused box (EqGear.boxes)
    int cell = 0;          // the focused choice of the grid
    int grid_box = -1;     // the box whose grid is open
    bool grid_placed = false; // the grid's focus was put on what the box has, once the grid was read
    float yaw = 0.0f;
    int turning = 0;       // -1, 0, 1: held keys
    bool dragging = false; // the figure held with the left mouse button
    float drag_x = 0.0f;
    int pad_held = -1;     // a d-pad direction held (SDL_GamepadButton), -1 none
    uint64_t pad_next_ms = 0;
    sticks::Sticks sticks;
    int scroll_key = 0;    // -1, 0, 1: I or K held
    float scroll_part = 0.0f; // of a pixel, left over
    uint64_t opened_ms = 0, last_ms = 0;
    bool scroll_wanted = false;
    bool info_hidden = false; // the Equipment page's words over the figure hidden (Space, Square)
    int menu_line = 0;        // the main menu's focused line
    bool from_menu = false;   // the pages were reached from the main menu: Back goes back to it
    EqGear gear{};
    std::string left_rml, detail_rml, prompts_rml, info_rml, slot_line_rml, title_rml, showcase_rml, below_rml;
};
Page page;

std::string escaped(const char *text) {
    std::string out;
    for (const char *c = text; *c; c++) {
        switch (*c) {
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '&': out += "&amp;"; break;
        case '"': out += "&quot;"; break;
        default: out += *c; break;
        }
    }
    return out;
}

const EqItem *focused_box() {
    return page.box >= 0 && page.box < page.gear.box_count ? &page.gear.boxes[page.box] : nullptr;
}

const EqItem *grid_box() {
    return page.grid_box >= 0 && page.grid_box < page.gear.box_count ? &page.gear.boxes[page.grid_box] : nullptr;
}

// the grid, once the game's thread has read the one asked for
bool grid_ready() {
    const EqItem *box = grid_box();
    return box != nullptr && page.gear.list_kind == box->kind && page.gear.list_slot == box->slot;
}

const EqItem *focused_choice() {
    return grid_ready() && page.cell >= 0 && page.cell < page.gear.list_count ? &page.gear.list[page.cell] : nullptr;
}

// A box's name: "Weapon 2", "Shortcut 3" (with the hands), "Helm"
std::string box_name(const EqItem &box) {
    std::string name = kind_names[box.kind];
    if (page.gear.hands && (box.kind == EQK_WEAPON || box.kind == EQK_MAGIC || box.kind == EQK_SHORTCUT)) {
        name += " " + std::to_string(box.slot + 1);
    }
    return name;
}

bool has_slots(const EqItem &box) {
    return page.gear.hands && (box.kind == EQK_WEAPON || box.kind == EQK_MAGIC || box.kind == EQK_SHORTCUT);
}

// ---- The boxes' rows -----------------------------------------------------------------------------------------------
// The weapons and the shield; the helm, armor, gauntlets and boots; the ring, bracelet and amulet; the magic; the
// shortcuts: each a row of boxes (the headings are kept for the code's sake, not shown)
struct Row {
    const char *heading;
    std::vector<int> boxes;
};

std::vector<Row> rows() {
    std::vector<Row> out = {{"Weapons", {}}, {"Armor", {}}, {"Accessories", {}}, {"Magic", {}}, {"Shortcuts", {}}};
    for (int i = 0; i < page.gear.box_count; i++) {
        int kind = page.gear.boxes[i].kind;
        int row = kind <= EQK_SHIELD ? 0 : kind <= EQK_BOOT ? 1 : kind <= EQK_AMULET ? 2 : kind == EQK_MAGIC ? 3 : 4;
        out[row].boxes.push_back(i);
    }
    if (!page.gear.hands) {
        out[3].heading = "Magic";
        out[4].heading = "Shortcut";
    }
    return out;
}

void find_box(const std::vector<Row> &all, int box, int *row, int *column) {
    for (size_t r = 0; r < all.size(); r++) {
        for (size_t c = 0; c < all[r].boxes.size(); c++) {
            if (all[r].boxes[c] == box) {
                *row = int(r);
                *column = int(c);
                return;
            }
        }
    }
    *row = *column = 0;
}

void move_box(int dx, int dy) {
    std::vector<Row> all = rows();
    int row, column;
    find_box(all, page.box, &row, &column);
    if (dy != 0) {
        int next = row + dy;
        while (next >= 0 && next < int(all.size()) && all[next].boxes.empty()) {
            next += dy;
        }
        if (next < 0 || next >= int(all.size())) {
            return;
        }
        row = next;
        column = std::min(column, int(all[row].boxes.size()) - 1);
    } else {
        column = std::clamp(column + dx, 0, int(all[row].boxes.size()) - 1);
    }
    if (page.box != all[row].boxes[column]) {
        page.box = all[row].boxes[column];
        equipment_sound(EQ_SOUND_MOVE);
    }
}

// Where a step in a grid of `count` lands: down past the end, onto the last row's last when there is a row below (the
// one under the focus being empty); nowhere new off the top or the foot; across, the ends held
int grid_step(int cell, int next, int dy, int count) {
    if (next >= 0 && next < count) {
        return next;
    }
    if (dy > 0 && cell / GRID_COLUMNS < (count - 1) / GRID_COLUMNS) {
        return count - 1;
    }
    if (dy != 0) {
        return cell;
    }
    return std::clamp(next, 0, count - 1);
}

void move_cell(int dx, int dy) {
    if (!grid_ready() || page.gear.list_count == 0) {
        return;
    }
    int next = page.cell + dx + dy * GRID_COLUMNS;
    next = grid_step(page.cell, next, dy, page.gear.list_count);
    if (page.cell != next) {
        page.cell = next;
        page.scroll_wanted = true;
        equipment_sound(EQ_SOUND_MOVE);
    }
}

void move_use(int dx, int dy);
void use_focused();

void move_menu(int dy);

void move(int dx, int dy) {
    if (page.tab == TAB_MENU) {
        move_menu(dy);
        return;
    }
    if (page.tab == TAB_STATUS) {
        return;
    }
    if (is_use_page(page.tab)) {
        move_use(dx, dy);
        return;
    }
    if (page.mode == BOXES) {
        move_box(dx, dy);
    } else {
        move_cell(dx, dy);
    }
}

// ---- Pictures: the game's own (figure.hpp's picture), as an element: <kf4-picture code="N"/> --------------------------
// (on the heap and never destroyed: Holyland shuts RmlUi down before the plugin's own objects go, and a texture let
// go of after that is memory RmlUi no longer has. Emptied each time the page closes: see set_open)
std::map<int, Rml::CallbackTexture> &picture_textures = *new std::map<int, Rml::CallbackTexture>;

// What poll asked for, for apply on the menus' thread (Holyland asks HL_EVENT_UI_POLL from its pictures' thread as well
// as the menus', and RmlUi is not to be used from two threads at once: its fonts and documents were damaged)
struct Request {
    bool open = false, close = false;
    Tab tab = TAB_EQUIPMENT;
    bool from_menu = false;
    bool quiet = false; // (no sound: back from the game's own screen, whose Back had its own)
};
std::mutex request_lock;
Request request;
std::atomic<bool> open_now{false};      // page.open, for poll
std::atomic<uint64_t> opened_at_ms{0};  // page.opened_ms, for poll


class PictureElement final : public Rml::Element {
public:
    explicit PictureElement(const Rml::String &tag) : Rml::Element(tag) {}

protected:
    void OnRender() override {
        Rml::RenderManager *render = GetRenderManager();
        int code = GetAttribute<int>("code", -1);
        const figure::Image *image = code >= 0 ? figure::picture(code) : nullptr;
        float opacity = GetComputedValues().opacity(); // (the geometry's own: RmlUi applies it to what it draws itself)
        if (render == nullptr || image == nullptr || image->width <= 1 || opacity <= 0.0f) {
            return;
        }
        auto found = picture_textures.find(code);
        if (found == picture_textures.end()) {
            found = picture_textures
                        .emplace(code, render->MakeCallbackTexture([image](const Rml::CallbackTextureInterface &maker) {
                            return maker.GenerateTexture(Rml::Span<const Rml::byte>(image->rgba.data(), image->rgba.size()),
                                                         Rml::Vector2i(image->width, image->height));
                        }))
                        .first;
        }
        // the picture square, whole in the box: the game keeps them at half their height (256 x 128) and draws them
        // on a square (menu/select2's quads are 80 x 80)
        Rml::Vector2f box = GetBox().GetSize(Rml::BoxArea::Content);
        float side = std::min(box.x, box.y);
        Rml::Vector2f size(side, side);
        if (code >= EQ_PICTURE_LABEL(0) && code < EQ_PICTURE_LABEL(200)) { // (a menu button: as wide as the game's, 4:1)
            size = Rml::Vector2f(std::min(box.x, box.y * 4.0f), std::min(box.x, box.y * 4.0f) / 4.0f);
        }
        if (!geometry_ || size != geometry_size_ || opacity != geometry_opacity_) {
            geometry_size_ = size;
            geometry_opacity_ = opacity;
            Rml::byte shade = Rml::byte(opacity * 255.0f + 0.5f);
            Rml::Mesh mesh;
            Rml::MeshUtilities::GenerateQuad(mesh, Rml::Vector2f(0, 0), size, Rml::ColourbPremultiplied(shade, shade, shade, shade),
                                             Rml::Vector2f(0, 0), Rml::Vector2f(1, 1));
            geometry_ = render->MakeGeometry(std::move(mesh));
        }
        Rml::Vector2f at = GetAbsoluteOffset(Rml::BoxArea::Content) + (box - size) * 0.5f;
        geometry_.Render(at, found->second);
    }

private:
    Rml::Geometry geometry_;
    Rml::Vector2f geometry_size_;
    float geometry_opacity_ = -1.0f;
};

Rml::ElementInstancerGeneric<PictureElement> picture_instancer;
Rml::ElementInstancerGeneric<panel::PanelElement> panel_instancer;

// ---- The figure, as an element: the newest picture the worker drew, over the element's box -----------------------------
class FigureElement;
FigureElement *figure_element; // (the page's one)

class FigureElement final : public Rml::Element {
public:
    explicit FigureElement(const Rml::String &tag) : Rml::Element(tag) {
        figure_element = this;
    }
    ~FigureElement() override {
        if (figure_element == this) {
            figure_element = nullptr;
        }
        // (the page's document goes at RmlUi's shutdown, before its textures are checked for leaks: the pictures'
        // textures, kept for the page across its openings, go with it, when Holyland is closed with the page open)
        picture_textures.clear();
    }

    // the size it is drawn at, in pixels (the context's units are the window's pixels)
    int pixel_width() {
        return int(GetBox().GetSize(Rml::BoxArea::Content).x + 0.5f);
    }
    int pixel_height() {
        return int(GetBox().GetSize(Rml::BoxArea::Content).y + 0.5f);
    }

protected:
    void OnRender() override {
        Rml::RenderManager *render = GetRenderManager();
        if (render == nullptr) {
            return;
        }
        uint64_t number = 0;
        std::shared_ptr<const figure::Image> image = figure::newest(&number);
        if (image == nullptr || image->width <= 1) {
            return;
        }
        if (number != shown_number_) {
            shown_number_ = number;
            texture_ = render->MakeCallbackTexture([image](const Rml::CallbackTextureInterface &maker) {
                return maker.GenerateTexture(Rml::Span<const Rml::byte>(image->rgba.data(), image->rgba.size()),
                                             Rml::Vector2i(image->width, image->height));
            });
        }
        Rml::Vector2f size = GetBox().GetSize(Rml::BoxArea::Content);
        if (!geometry_ || size != geometry_size_) {
            geometry_size_ = size;
            Rml::Mesh mesh;
            Rml::MeshUtilities::GenerateQuad(mesh, Rml::Vector2f(0, 0), size, Rml::ColourbPremultiplied(255, 255, 255, 255),
                                             Rml::Vector2f(0, 0), Rml::Vector2f(1, 1));
            geometry_ = render->MakeGeometry(std::move(mesh));
        }
        geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content), texture_);
    }

private:
    uint64_t shown_number_ = 0;
    Rml::CallbackTexture texture_;
    Rml::Geometry geometry_;
    Rml::Vector2f geometry_size_;
};

Rml::ElementInstancerGeneric<FigureElement> figure_instancer;

// ---- The page's text --------------------------------------------------------------------------------------------------
std::string picture_rml(const EqItem &item) {
    if (item.empty || item.picture < 0) {
        return "";
    }
    std::string rml = "<kf4-picture code=\"" + std::to_string(item.picture) + "\"/>";
    if (item.count >= 0) {
        rml += "<span class=\"eq-count\">" + std::to_string(item.count) + "</span>"; // (how many are carried)
    }
    return rml;
}

std::string boxes_rml() {
    std::string rml;
    for (const Row &row : rows()) {
        if (row.boxes.empty()) {
            continue;
        }
        rml += "<div class=\"eq-row\">"; // (no headings: the pictures say what each row is)
        for (int i : row.boxes) {
            const EqItem &box = page.gear.boxes[i];
            std::string classes = "eq-box";
            if (box.empty) {
                classes += " empty";
            }
            if (box.away) {
                classes += " away";
            }
            if (has_slots(box) && box.in_hand) {
                classes += " in-hand";
            }
            rml += "<div class=\"" + classes + "\" id=\"eq-box-" + std::to_string(i) + "\" data-box=\"" +
                   std::to_string(i) + "\">" + picture_rml(box);
            if (box.empty) { // (a ghost of what goes in it: a common one of its kind, grey and faint)
                static const int ghosts[EQK_COUNT] = {1001, 2001, 3002, 4001, 5001, 6001, 7001, 8001, 9001,
                                                      EQ_PICTURE_SPELL(1), 6, -1, -1};
                if (ghosts[box.kind] >= 0) {
                    rml += "<kf4-picture code=\"" + std::to_string(ghosts[box.kind] | EQ_PICTURE_GHOST) + "\"/>";
                }
            }
            if (has_slots(box)) {
                rml += "<span class=\"eq-slot-number\">" + std::to_string(box.slot + 1) + "</span>";
            }
            rml += "</div>";
        }
        rml += "</div>";
    }
    return rml;
}

std::string grid_rml() {
    const EqItem *box = grid_box();
    if (box == nullptr) {
        return "";
    }
    std::string rml = "<div id=\"eq-grid\">";
    if (!grid_ready()) {
        return rml + "</div>";
    }
    for (int i = 0; i < page.gear.list_count; i++) {
        const EqItem &choice = page.gear.list[i];
        std::string classes = "eq-cell";
        if (choice.value == box->value && !(box->away && choice.empty)) {
            classes += " equipped";
        }
        if (choice.empty) {
            classes += " empty";
        }
        rml += "<div class=\"" + classes + "\" id=\"eq-cell-" + std::to_string(i) + "\" data-cell=\"" +
               std::to_string(i) + "\">" + picture_rml(choice);
        if (choice.empty) {
            rml += "<span class=\"eq-empty-label\">None</span>";
        }
        if (classes.find(" equipped") != std::string::npos) {
            rml += "<div class=\"eq-badge\"></div>"; // (the game's own "E")
        }
        rml += "</div>";
    }
    return rml + "</div>";
}

const char *const stat_names[9] = {"Slash", "Hit", "Stab", "Fire", "Earth", "Wind", "Water", "Light", "Dark"};

std::string tenths(int value) {
    char text[32];
    std::snprintf(text, sizeof text, "%d.%d", value / 10, value % 10);
    return text;
}

// A number, and with `after` (from, to) what it would become: an arrow, lighter going up, redder going down
std::string compared(int now, const int *after, bool lower_is_better = false, bool in_tenths = false) {
    auto text = [&](int v) { return in_tenths ? tenths(v) : std::to_string(v); };
    if (after == nullptr || *after == now) {
        return "<span class=\"eq-value\">" + text(now) + "</span>";
    }
    bool better = lower_is_better ? *after < now : *after > now;
    return "<span class=\"eq-value\">" + text(now) + "</span><span class=\"eq-arrow\">&#x2192;</span><span class=\"eq-value " +
           (better ? "up" : "down") + "\">" + text(*after) + "</span>";
}

// Nine numbers under a heading, three to a row: Slash, Hit, Stab; Fire, Earth, Wind; Water, Light, Dark
std::string stats_rml(const char *heading, const short *now, const short *after) {
    std::string rml = "<div class=\"eq-stat-head\">" + std::string(heading) + "</div><div class=\"eq-stats\">";
    for (int i = 0; i < 9; i++) {
        int to = after != nullptr ? after[i] : 0;
        rml += "<div class=\"eq-stat\"><span class=\"eq-stat-label\">" + std::string(stat_names[i]) + "</span>" +
               compared(now[i], after != nullptr ? &to : nullptr) + "</div>";
    }
    return rml + "</div>";
}

// The resistance to the six ailments, two to a row, and with `after` what it would become
const char *const resist_names[6] = {"Poison", "Paralysis", "Darkness", "Curse", "Slow", "Magic Seal"};

std::string resist_rml(const char *heading, const short *now, const short *after) {
    std::string rml = "<div class=\"eq-stat-head\">" + std::string(heading) + "</div><div class=\"eq-stats\">";
    for (int i = 0; i < 6; i++) {
        std::string value;
        if (after != nullptr && after[i] != now[i]) {
            value = "<span class=\"eq-value\">" + std::to_string(now[i]) +
                    "%</span><span class=\"eq-arrow\">&#x2192;</span><span class=\"eq-value " +
                    (after[i] > now[i] ? "up" : "down") + "\">" + std::to_string(after[i]) + "%</span>";
        } else {
            value = "<span class=\"eq-value\">" + std::to_string(now[i]) + "%</span>";
        }
        rml += "<div class=\"eq-stat st-half\"><span class=\"eq-stat-label\">" + std::string(resist_names[i]) +
               "</span>" + value + "</div>";
    }
    return rml + "</div>";
}

// The top of the middle, the same on the Equipment and Items pages: the name across the whole width; under it, on the
// left, what it is (a category, a box) with its notes and facts, and on the right its picture in a frame of ice
std::string item_head_rml(const std::string &name, bool empty, const std::string &kind, const std::string &words,
                          int picture) {
    return "<div class=\"eq-detail-name" + std::string(empty ? " empty" : "") + "\">" + name +
           "</div><div class=\"sc-head\"><div class=\"sc-words\"><div class=\"eq-detail-slot\">" + kind + "</div>" +
           words +
           "</div><div class=\"sc-frame eq-framed\"><kf4-panel/><div class=\"ice ice-top\"></div><div class=\"ice ice-bottom\"></div>"
           "<div class=\"ice ice-left\"></div><div class=\"ice ice-right\"></div>" +
           (picture >= 0 && !empty ? "<kf4-picture code=\"" + std::to_string(picture) + "\"/>" : std::string()) +
           "</div></div>";
}

// An item's facts: its length, weight, condition, MP and how many are held, those it has
std::string facts_rml(const EqItem &shown) {
    std::string words;
    if (shown.length >= 0) {
        words += "<div class=\"eq-fact\"><span>Length</span><span>" + tenths(shown.length) + " ft</span></div>";
    }
    if (shown.weight > 0) {
        words += "<div class=\"eq-fact\"><span>Weight</span><span>" + tenths(shown.weight) + "</span></div>";
    }
    if (shown.condition >= 0) {
        words += "<div class=\"eq-fact\"><span>Condition</span><span>" + std::to_string(shown.condition) + "%</span></div>";
    }
    if (shown.mp > 0) {
        words += "<div class=\"eq-fact\"><span>MP</span><span>" + std::to_string(shown.mp) + "</span></div>";
    }
    if (shown.count >= 0) {
        words += "<div class=\"eq-fact\"><span>No. Held</span><span>" + std::to_string(shown.count) + "</span></div>";
    }
    return words;
}

// The "details_below" setting's Equipment page: the focused item under the boxes, in place of over the figure. Its
// picture in a small frame, its name and facts beside it, and its numbers and the game's description under them,
// those scrolling when they are longer than the room (no slot line: the one over the boxes says it)
std::string detail_below_rml() {
    const EqItem *box = page.mode == GRID ? grid_box() : focused_box();
    const EqItem *shown = page.mode == GRID ? focused_choice() : box;
    const EqGear &g = page.gear;
    if (shown == nullptr) {
        return "";
    }
    // (the picture unframed: the place is small, and the picture the larger without the wisps)
    std::string rml = "<div class=\"eb-head\"><div class=\"eb-picture\">" +
                      (shown->picture >= 0 && !shown->empty ? "<kf4-picture code=\"" + std::to_string(shown->picture) + "\"/>"
                                                            : std::string()) +
                      "</div><div class=\"eb-words\"><div class=\"eq-detail-name" + std::string(shown->empty ? " empty" : "") +
                      "\">" + (shown->empty ? std::string("None") : escaped(shown->name)) + "</div>";
    if (!shown->empty) {
        rml += "<div class=\"eq-facts\">" + facts_rml(*shown) + "</div>";
    }
    rml += "</div></div><div id=\"eb-scroll\">";
    if (!shown->empty) {
        if (shown->numbers_kind != 0) {
            rml += stats_rml(shown->numbers_kind == EQ_ATTACK ? "Offense" : "Defense", shown->numbers, nullptr);
        }
        if (shown->has_resist) {
            rml += resist_rml("Resistance", shown->resist, nullptr);
        }
        if (g.focus.kind == shown->kind && g.focus.value == shown->value && g.focus.text[0]) {
            rml += "<div class=\"eq-text\">" + escaped(g.focus.text) + "</div>";
        }
    }
    return rml + "</div>";
}

// The keyboard key a turn key is bound to (the "turn_left" and "turn_right" keys: Z and C unless the player chose
// others); SDL_SCANCODE_UNKNOWN when it is unbound or bound to something else
SDL_Scancode turn_key(const char *key) {
    const char *name = equipment_api->key_name(equipment_mod, key);
    if (name == nullptr || std::strncmp(name, "key:", 4) != 0) {
        return SDL_SCANCODE_UNKNOWN;
    }
    return SDL_GetScancodeFromName(name + 4);
}

bool details_below() {
    return equipment_api->setting(equipment_mod, "details_below") != 0;
}

// The Equipment page's middle, over the figure: the focused box's or choice's item, as the Items page shows an item
std::string detail_item_rml() {
    const EqItem *box = page.mode == GRID ? grid_box() : focused_box();
    const EqItem *shown = page.mode == GRID ? focused_choice() : box;
    const EqGear &g = page.gear;
    if (shown == nullptr) {
        return "";
    }
    std::string words;
    if (page.mode == BOXES && has_slots(*shown) && shown->in_hand) {
        words += "<div class=\"eq-detail-note\">In hand</div>";
    }
    if (page.mode == BOXES && shown->away) {
        words += "<div class=\"eq-detail-note\">Put away while a two-handed weapon is held</div>";
    }
    if (page.mode == GRID && box != nullptr && shown->value == box->value && !(box->away && shown->empty)) {
        words += "<div class=\"eq-detail-note\">Equipped</div>";
    }
    if (!shown->empty) {
        words += "<div class=\"eq-facts st-gap\">" + facts_rml(*shown) + "</div>";
    }
    std::string rml = item_head_rml(shown->empty ? std::string("None") : escaped(shown->name), shown->empty,
                                    box != nullptr ? box_name(*box) : std::string(), words, shown->picture);
    if (!shown->empty) {
        if (shown->numbers_kind != 0) {
            rml += stats_rml(shown->numbers_kind == EQ_ATTACK ? "Offense" : "Defense", shown->numbers, nullptr);
        }
        if (shown->has_resist) {
            rml += resist_rml("Resistance", shown->resist, nullptr);
        }
        // the game's own description, once the game's thread has read it for this item
        if (g.focus.kind == shown->kind && g.focus.value == shown->value && g.focus.text[0]) {
            rml += "<div class=\"eq-text\">" + escaped(g.focus.text) + "</div>";
        }
    }
    return rml;
}

std::string load_rml(const EqStats *after);
std::string character_status_rml(const EqStats *after, bool attributes);

// The Equipment page's right: the player, as now, and while choosing, as they would be with the focused choice
std::string detail_player_rml() {
    const EqItem *shown = page.mode == GRID ? focused_choice() : focused_box();
    const EqGear &g = page.gear;
    const EqStats &now = g.stats;
    const EqStats *after = nullptr;
    if (page.mode == GRID && shown != nullptr && g.focus.has_after && g.focus.kind == shown->kind &&
        g.focus.value == shown->value) {
        after = &g.focus.after;
    }
    (void)now;
    return character_status_rml(after, true);
}

// The equip load and the weight ratio, as Dark Souls has them with the player's numbers (and while choosing, as they
// would be)
std::string load_rml(const EqStats *after) {
    const EqGear &g = page.gear;
    int weight = after ? after->weight : g.stats.weight, max = after ? after->max_weight : g.stats.max_weight;
    auto ratio = [](int w, int m) {
        char text[32];
        std::snprintf(text, sizeof text, "%.1f%%", m > 0 ? 100.0 * w / m : 0.0);
        return std::string(text);
    };
    std::string heavy = weight > max ? " heavy" : "";
    std::string load = after && after->weight != g.stats.weight
                           ? compared(g.stats.weight, &after->weight, true, true)
                           : "<span class=\"eq-value\">" + tenths(g.stats.weight) + "</span>";
    std::string percent = "<span class=\"eq-value\">" + ratio(g.stats.weight, g.stats.max_weight) + "</span>";
    if (after && (after->weight != g.stats.weight || after->max_weight != g.stats.max_weight)) {
        bool better = after->weight * 1.0 / std::max(1, after->max_weight) < g.stats.weight * 1.0 / std::max(1, g.stats.max_weight);
        percent += "<span class=\"eq-arrow\">&#x2192;</span><span class=\"eq-value " + std::string(better ? "up" : "down") +
                   "\">" + ratio(after->weight, after->max_weight) + "</span>";
    }
    return "<div class=\"eq-facts st-gap\"><div class=\"eq-fact" + heavy + "\"><span>Equip Load</span><span>" + load +
           " / " + tenths(max) + "</span></div><div class=\"eq-fact" + heavy + "\"><span>Weight Ratio</span><span>" +
           percent + "</span></div></div>";
}

// Over the boxes: the focused box's name (choosing: the box's), and its state
std::string slot_line_rml() {
    const EqItem *box = page.mode == GRID ? grid_box() : focused_box();
    if (box == nullptr) {
        return "";
    }
    std::string rml = box_name(*box);
    if (page.mode == GRID) {
        // (the grid is open: its box's name alone)
    } else if (has_slots(*box) && box->in_hand) {
        rml += "<span class=\"eq-slot-state\">In hand</span>";
    } else if (box->away) {
        rml += "<span class=\"eq-slot-state\">Put away</span>";
    }
    return rml;
}

// ---- The Status page --------------------------------------------------------------------------------------------------
const char *const ailment_names[6] = {"Poison", "Paralysis", "Darkness", "Curse", "Slow", "Magic Seal"};
constexpr double METERS_A_UNIT = 1.75 / 230.0; // (the player is 230 units tall: some 1.75 m)

std::string duration(long long seconds) {
    char text[32];
    std::snprintf(text, sizeof text, "%lld:%02lld:%02lld", seconds / 3600, seconds / 60 % 60, seconds % 60);
    return text;
}

std::string distance(double units) {
    char text[32];
    double meters = units * METERS_A_UNIT;
    if (meters < 1000.0) {
        std::snprintf(text, sizeof text, "%.0f m", meters);
    } else {
        std::snprintf(text, sizeof text, "%.2f km", meters / 1000.0);
    }
    return text;
}

std::string fact(const std::string &label, const std::string &value, const char *classes = "") {
    return "<div class=\"eq-fact " + std::string(classes) + "\"><span>" + label + "</span><span>" + value + "</span></div>";
}

// A row with a bar under it: how far toward the next step
std::string progress(const std::string &label, const std::string &value, float part) {
    char width[32];
    std::snprintf(width, sizeof width, "%.1f%%", std::clamp(part, 0.0f, 1.0f) * 100.0f);
    return fact(label, value) + "<div class=\"st-bar\"><div class=\"st-bar-fill\" style=\"width: " + width +
           ";\"></div></div>";
}

std::string status_left_rml() {
    const EqGear &g = page.gear;
    if (!g.status_valid) {
        return "";
    }
    const PortStatsSnapshot &s = g.status;
    std::string rml = "<div class=\"st-scroll\">";
    rml += "<div class=\"eq-stat-head\">Character</div>";
    rml += fact("Level", std::to_string(s.level));
    rml += fact("Experience", std::to_string(s.experience));
    if (s.level_to > 0) {
        int span = s.level_to - s.level_from;
        rml += progress("Next Level", std::to_string(s.level_to - s.experience) + (s.fortune ? " (x2)" : ""),
                        span > 0 ? float(s.experience - s.level_from) / float(span) : 1.0f);
    }
    rml += fact("HP", std::to_string(g.hp) + " / " + std::to_string(g.hp_max));
    rml += fact("MP", std::to_string(g.mp) + " / " + std::to_string(g.mp_max));
    // Physical and Magical, each with a bar under it: the weapon hits (spells) toward the next point, 100 a point
    std::string physical = std::to_string(s.power_base) +
                           (s.power != s.power_base ? " (" + std::to_string(s.power) + " in effect)" : "");
    rml += s.power_base < 999 ? progress("Physical", physical, s.power_uses / 100.0f) : fact("Physical", physical);
    std::string magical = std::to_string(s.magic_base) +
                          (s.magic != s.magic_base ? " (" + std::to_string(s.magic) + " in effect)" : "");
    rml += s.magic_base < 999 ? progress("Magical", magical, s.magic_uses / 100.0f) : fact("Magical", magical);
    const PortStatsItem &w = s.items[0];
    if (!w.none && w.item != 0) {
        if (w.weapon_level < 3) { // (Player_CountWeaponUse: level 2 at 180 hits, 3 at 480; the bar toward the next)
            int from = w.weapon_level == 1 ? 0 : 180, to = w.weapon_level == 1 ? 180 : 480;
            rml += progress("Weapon Level", std::to_string(w.weapon_level), float(w.weapon_uses - from) / float(to - from));
        } else {
            rml += fact("Weapon Level", "3");
        }
    }
    rml += fact("Gold", std::to_string(g.gold));
    rml += load_rml(nullptr);

    const EqRecords &r = g.records;
    rml += "<div class=\"eq-stat-head st-gap\">Records</div>";
    rml += fact("Play Time", duration(g.game_seconds)); // (the game's own, as its saves show it)
    rml += fact("Distance Traveled", distance(r.distance));
    rml += fact("Enemies Killed", std::to_string(r.kills));
    rml += fact("Hits Landed", std::to_string(r.hits_dealt) + " (" + std::to_string(r.damage_dealt) + " damage)");
    rml += fact("Hits Taken", std::to_string(r.hits_taken) + " (" + std::to_string(r.damage_taken) + " damage)");
    rml += fact("Spells Cast", std::to_string(r.spells_cast));
    rml += fact("Items Used", std::to_string(r.items_used));
    return rml + "</div>";
}

std::string status_right_rml() {
    const EqGear &g = page.gear;
    if (!g.status_valid) {
        return "";
    }
    const PortStatsSnapshot &s = g.status;
    std::string rml = "<div class=\"st-scroll\">";
    // the nine kinds, offense and defense side by side, as the game's own Status screen has them
    rml += "<div class=\"st-table-head\"><span></span><span>Offense</span><span>Defense</span></div>";
    for (int i = 0; i < 9; i++) {
        rml += "<div class=\"st-table-row\"><span>" + std::string(stat_names[i]) + "</span><span>" +
               std::to_string(s.attack[i]) + "</span><span>" + std::to_string(s.defence[i]) + "</span></div>";
    }
    // the ailments: what keeps each off, and those running with their time left
    rml += "<div class=\"eq-stat-head st-gap\">Resistance</div><div class=\"eq-stats\">";
    for (int i = 0; i < 6; i++) {
        rml += "<div class=\"eq-stat st-half\"><span class=\"eq-stat-label\">" + std::string(ailment_names[i]) +
               "</span><span class=\"eq-value\">" + std::to_string(s.ailment_defence[i]) + "%</span></div>";
    }
    rml += "</div>";
    std::string condition;
    for (int i = 0; i < 6; i++) {
        if (s.ailment_frames[i] > 0) {
            condition += fact(ailment_names[i], duration(s.ailment_frames[i] / PORT_STATS_GAME_FPS), "bad");
        }
    }
    for (int i = 0; i < s.timer_count; i++) {
        condition += fact(escaped(s.timers[i].text), duration(s.timers[i].frames / PORT_STATS_GAME_FPS));
    }
    rml += "<div class=\"eq-stat-head st-gap\">Condition</div>";
    rml += condition.empty() ? "<div class=\"st-line\">Normal</div>" : condition;
    // what is worn does besides its numbers
    if (s.effect_count > 0) {
        rml += "<div class=\"eq-stat-head st-gap\">Effects</div>";
        for (int i = 0; i < s.effect_count; i++) {
            rml += "<div class=\"st-line\">" + escaped(s.effects[i].text);
            if (s.effects[i].item[0]) {
                rml += "<span class=\"st-source\">" + escaped(s.effects[i].item) + "</span>";
            }
            rml += "</div>";
        }
    }
    return rml + "</div>";
}

// ---- The main menu ----------------------------------------------------------------------------------------------------
bool journal_on() {
    return equipment_api->mod_active("kf4-journal") != 0;
}

// The game's buttons down the left, each twice: as drawn, and lit (the focused line's, pulsing: before_update)
std::string menu_left_rml() {
    std::string rml = "<div id=\"mm-lines\">";
    for (int i = 0; i < MENU_LINES; i++) {
        rml += "<div class=\"mm-line\" id=\"mm-line-" + std::to_string(i) +
               "\" data-line=\"" + std::to_string(i) + "\"><kf4-picture class=\"mm-plain\" code=\"" +
               std::to_string(EQ_PICTURE_LABEL(menu_lines[i].block)) + "\"/><kf4-picture class=\"mm-lit\" id=\"mm-lit-" +
               std::to_string(i) + "\" code=\"" + std::to_string(EQ_PICTURE_LABEL_LIT(menu_lines[i].block)) + "\"/></div>";
    }
    return rml + "</div>";
}

// The right: the character's status, with how far toward the next level, Physical and Magical point and weapon level
std::string menu_status_rml() {
    const EqGear &g = page.gear;
    std::string rml = "<div class=\"st-scroll\"><div class=\"eq-status-head\">Character Status</div>";
    if (g.status_valid) {
        const PortStatsSnapshot &s = g.status;
        rml += fact("Level", std::to_string(s.level));
        rml += fact("Experience", std::to_string(s.experience));
        if (s.level_to > 0) {
            int span = s.level_to - s.level_from;
            rml += progress("Next Level", std::to_string(s.level_to - s.experience) + (s.fortune ? " (x2)" : ""),
                            span > 0 ? float(s.experience - s.level_from) / float(span) : 1.0f);
        }
        rml += fact("HP", std::to_string(g.hp) + " / " + std::to_string(g.hp_max));
        rml += fact("MP", std::to_string(g.mp) + " / " + std::to_string(g.mp_max));
        std::string physical = std::to_string(s.power_base) +
                               (s.power != s.power_base ? " (" + std::to_string(s.power) + " in effect)" : "");
        rml += s.power_base < 999 ? progress("Physical", physical, s.power_uses / 100.0f) : fact("Physical", physical);
        std::string magical = std::to_string(s.magic_base) +
                              (s.magic != s.magic_base ? " (" + std::to_string(s.magic) + " in effect)" : "");
        rml += s.magic_base < 999 ? progress("Magical", magical, s.magic_uses / 100.0f) : fact("Magical", magical);
        const PortStatsItem &w = s.items[0];
        if (!w.none && w.item != 0) {
            if (w.weapon_level < 3) { // (level 2 at 180 hits, 3 at 480: the bar toward the next)
                int from = w.weapon_level == 1 ? 0 : 180, to = w.weapon_level == 1 ? 180 : 480;
                rml += progress("Weapon Level", std::to_string(w.weapon_level),
                                float(w.weapon_uses - from) / float(to - from));
            } else {
                rml += fact("Weapon Level", "3");
            }
        }
        rml += fact("Gold", std::to_string(g.gold));
        std::string condition;
        for (int i = 0; i < 6; i++) {
            if (s.ailment_frames[i] > 0) {
                condition += fact(ailment_names[i], duration(s.ailment_frames[i] / PORT_STATS_GAME_FPS), "bad");
            }
        }
        for (int i = 0; i < s.timer_count; i++) {
            condition += fact(escaped(s.timers[i].text), duration(s.timers[i].frames / PORT_STATS_GAME_FPS));
        }
        rml += "<div class=\"eq-stat-head st-gap\">Condition</div>";
        rml += condition.empty() ? "<div class=\"st-line\">Normal</div>" : condition;
    }
    rml += load_rml(nullptr);
    return rml + "</div>";
}

void move_menu(int dy) {
    if (dy == 0) {
        return;
    }
    page.menu_line = (page.menu_line + dy + MENU_LINES) % MENU_LINES;
    equipment_sound(EQ_SOUND_MOVE);
}

void set_open(bool open);

// The Equipment page's words over the figure, hidden or shown
bool details_below();

void toggle_info() {
    if (page.tab != TAB_EQUIPMENT || details_below()) {
        return;
    }
    page.info_hidden = !page.info_hidden;
    equipment_sound(EQ_SOUND_MOVE);
}

// ---- The Items and Magic pages ------------------------------------------------------------------------------------------
// A key: nothing to use it on from here, which goes without saying (no dimming, note or Use)
bool is_key(const EqItem &it) {
    return it.kind == EQK_ITEM && it.category == EQ_CATEGORY_KEYS;
}

// What the page shows of the game's list (EqGear.list, EQK_ITEM or EQK_CAST): the Items page's category's, the Magic
// page's all; as indices into the list
bool use_list_ready() {
    return (page.tab == TAB_ITEMS && page.gear.list_kind == EQK_ITEM) ||
           (page.tab == TAB_MAGIC && page.gear.list_kind == EQK_CAST) ||
           (page.tab == TAB_ARRANGE && page.gear.list_kind == EQK_ARRANGE);
}

int &current_category() {
    return page.tab == TAB_ARRANGE ? page.arrange_category : page.category;
}

std::vector<int> categories_held() {
    std::vector<int> out;
    if (!use_list_ready() || !has_categories(page.tab)) {
        return out;
    }
    for (int c = 0; c < EQ_ARRANGE_CATEGORY_COUNT; c++) {
        for (int i = 0; i < page.gear.list_count; i++) {
            if (page.gear.list[i].category == c) {
                out.push_back(c);
                break;
            }
        }
    }
    return out;
}

std::vector<int> shown_choices() {
    std::vector<int> out;
    if (!use_list_ready()) {
        return out;
    }
    for (int i = 0; i < page.gear.list_count; i++) {
        if (!has_categories(page.tab) || page.gear.list[i].category == current_category()) {
            out.push_back(i);
        }
    }
    return out;
}

int &use_cell() {
    return page.tab == TAB_ITEMS ? page.item_cell : page.tab == TAB_ARRANGE ? page.arrange_cell : page.magic_cell;
}

const EqItem *focused_use() {
    std::vector<int> shown = shown_choices();
    int cell = use_cell();
    return cell >= 0 && cell < int(shown.size()) ? &page.gear.list[shown[cell]] : nullptr;
}

// The Items page's category in hand stays one the player has items in
void settle_category() {
    std::vector<int> held = categories_held();
    if (!held.empty() && std::find(held.begin(), held.end(), current_category()) == held.end()) {
        current_category() = held[0];
        use_cell() = 0;
    }
}

void step_category(int step) {
    std::vector<int> held = categories_held();
    if (held.size() < 2) {
        equipment_sound(EQ_SOUND_REFUSED);
        return;
    }
    int at = int(std::find(held.begin(), held.end(), current_category()) - held.begin());
    current_category() = held[(at + step + int(held.size())) % int(held.size())];
    use_cell() = 0;
    page.scroll_wanted = true;
    equipment_sound(EQ_SOUND_MOVE);
}

void move_use(int dx, int dy) {
    int count = int(shown_choices().size());
    if (count == 0) {
        return;
    }
    int &cell = use_cell();
    int next = cell + dx + dy * GRID_COLUMNS;
    next = grid_step(cell, next, dy, count);
    if (next != cell) {
        cell = next;
        page.scroll_wanted = true;
        equipment_sound(EQ_SOUND_MOVE);
    }
}

// The left: the categories (Items) and the grid
std::string use_left_rml() {
    std::string rml;
    if (has_categories(page.tab)) {
        std::vector<int> held = categories_held();
        rml += "<div id=\"eq-cats\"><span class=\"eq-cat-key\">" +
               prompt_glyphs::input(ui::PadButton::left_shoulder, "Q") + "</span>";
        for (int c : held) {
            bool shown = c == current_category();
            rml += "<div class=\"eq-cat" + std::string(shown ? " shown" : "") + "\" data-cat=\"" + std::to_string(c) +
                   "\"><kf4-picture code=\"" + std::to_string(category_icon(c) | (shown ? 0 : EQ_PICTURE_GHOST)) +
                   "\"/></div>";
        }
        rml += "<span class=\"eq-cat-key\">" + prompt_glyphs::input(ui::PadButton::right_shoulder, "E") +
               "</span></div>";
    }
    rml += "<div id=\"eq-grid\">";
    std::vector<int> shown = shown_choices();
    for (size_t n = 0; n < shown.size(); n++) {
        const EqItem &it = page.gear.list[shown[n]];
        bool dim = page.tab != TAB_ARRANGE && !it.usable && !is_key(it);
        rml += "<div class=\"eq-cell\" id=\"eq-cell-" + std::to_string(n) + "\" data-cell=\"" + std::to_string(n) + "\">" +
               picture_rml(it) + (dim ? "<div class=\"eq-dim\"></div>" : "") +
               (page.tab == TAB_ARRANGE ? "<div class=\"eq-dot\"></div>" : "") + "</div>"; // (the game's dot: shown by
               // the cell's "listed" class, set as the focus is, so showing or hiding one doesn't write the grid again)
    }
    if (use_list_ready() && shown.empty()) {
        rml += "<div class=\"st-line\">" +
               std::string(page.tab == TAB_MAGIC ? "No spells to cast from here." : "Nothing carried.") + "</div>";
    }
    return rml + "</div>";
}

// The middle: the focused item or spell large on the stage, and under it what it does and the game's own words for it
std::string showcase_rml() {
    const EqItem *it = focused_use();
    if (it == nullptr) {
        return "";
    }
    const EqGear &g = page.gear;
    std::string words = "<div class=\"eq-facts st-gap\">";
    if (page.tab == TAB_ARRANGE) { // (how many, and whether the other menus list it: the game's orange dot)
        words += fact("No. Held", std::to_string(it->count));
        words += "</div><div class=\"eq-detail-note\">" +
                 std::string(it->shown ? "Shown in the other menus" : "Hidden from the other menus") + "</div><div>";
    } else if (it->kind == EQK_ITEM) {
        words += fact("No. Held", std::to_string(it->count));
    } else {
        words += fact("MP", std::to_string(it->mp) + " / " + std::to_string(g.mp), g.mp < it->mp ? "bad" : "");
        words += fact("Magic Gauge", g.magic_gauge_full ? "Full" : "Filling", g.magic_gauge_full ? "" : "bad");
    }
    words += "</div>";
    std::string rml = item_head_rml(escaped(it->name), false,
                                    page.tab == TAB_ARRANGE || it->kind == EQK_ITEM ? std::string(category_names[it->category])
                                                                                    : std::string("Spell"),
                                    words, it->picture);
    if (page.tab == TAB_ARRANGE) { // (equipment: its numbers, as the Equipment page shows them)
        if (it->numbers_kind != 0) {
            rml += stats_rml(it->numbers_kind == EQ_ATTACK ? "Offense" : "Defense", it->numbers, nullptr);
        }
        if (it->has_resist) {
            rml += resist_rml("Resistance", it->resist, nullptr);
        }
    }
    bool focus_read = g.focus.kind == it->kind && g.focus.value == it->value;
    if (focus_read && g.focus.line_count > 0) {
        rml += "<div class=\"sc-lines\">";
        for (int i = 0; i < g.focus.line_count; i++) {
            rml += "<div class=\"st-line\">" + escaped(g.focus.lines[i]) + "</div>";
        }
        rml += "</div>";
    }
    if (focus_read && g.focus.text[0]) {
        rml += "<div class=\"eq-text\">" + escaped(g.focus.text) + "</div>";
    }
    if (!it->usable && page.tab != TAB_ARRANGE && !is_key(*it)) {
        std::string why = it->kind == EQK_ITEM ? "Not used from here." : g.mp < it->mp ? "Not enough MP." : "The magic gauge is not full.";
        rml += "<div class=\"eq-detail-note sc-why\">" + why + "</div>";
    }
    return rml;
}

// The right, on every page but Status: the character's status (and while choosing equipment, as it would be with the
// focused choice); on the Equipment page with the attributes, offense and defense, at its foot
std::string character_status_rml(const EqStats *after, bool attributes) {
    const EqGear &g = page.gear;
    const EqStats &now = g.stats;
    std::string rml = "<div class=\"st-scroll\"><div class=\"eq-status-head\">Character Status</div>";
    if (g.status_valid) {
        const PortStatsSnapshot &s = g.status;
        rml += fact("Level", std::to_string(s.level));
        rml += fact("HP", std::to_string(g.hp) + " / " + compared(now.hp_max, after ? &after->hp_max : nullptr));
        rml += fact("MP", std::to_string(g.mp) + " / " + compared(now.mp_max, after ? &after->mp_max : nullptr));
        rml += fact("Physical", std::to_string(s.power_base));
        rml += fact("Magical", std::to_string(s.magic_base));
        rml += fact("Gold", std::to_string(g.gold));
        std::string condition;
        for (int i = 0; i < 6; i++) {
            if (s.ailment_frames[i] > 0) {
                condition += fact(ailment_names[i], duration(s.ailment_frames[i] / PORT_STATS_GAME_FPS), "bad");
            }
        }
        for (int i = 0; i < s.timer_count; i++) {
            condition += fact(escaped(s.timers[i].text), duration(s.timers[i].frames / PORT_STATS_GAME_FPS));
        }
        rml += "<div class=\"eq-stat-head st-gap\">Condition</div>";
        rml += condition.empty() ? "<div class=\"st-line\">Normal</div>" : condition;
    }
    rml += load_rml(after);
    if (attributes) {
        rml += "<div class=\"st-gap\"></div>";
        rml += stats_rml("Offense", now.attack, after ? after->attack : nullptr);
        rml += stats_rml("Defense", now.defense, after ? after->defense : nullptr);
        rml += resist_rml("Resistance", now.resist, after ? after->resist : nullptr);
    }
    return rml + "</div>";
}

std::string use_right_rml() {
    return character_status_rml(nullptr, false);
}

void use_focused() {
    const EqItem *it = focused_use();
    if (page.tab == TAB_ARRANGE) { // (shown in the other menus, or not; the page stays)
        if (it == nullptr) {
            equipment_sound(EQ_SOUND_REFUSED);
            return;
        }
        equipment_sound(EQ_SOUND_CHOOSE);
        equipment_toggle(it->item);
        return;
    }
    if (it == nullptr || !it->usable) {
        equipment_sound(EQ_SOUND_REFUSED);
        return;
    }
    equipment_sound(EQ_SOUND_CHOOSE);
    if (it->kind == EQK_ITEM) {
        equipment_use(it->value);
    } else {
        equipment_cast_spell(it->value);
    }
    set_open(false); // (and once it has closed, the game's thread uses or casts it: plugin.cpp)
}

std::string prompt(const std::string &keys, const char *what) {
    return "<prompt>" + keys + std::string(what) + "</prompt>";
}

// What the right stick, I and K, and Page Up and Down scroll: the page's words (the item's, on the Status page the left
// side), then the character's on the right, those that are longer than their room
Rml::Element *words_part() {
    return page.document->QuerySelector(page.tab == TAB_STATUS ? "#eq-left .st-scroll"
                                        : page.tab == TAB_EQUIPMENT && details_below() ? "#eb-scroll" : "#eq-info");
}

Rml::Element *character_part() {
    return page.document->QuerySelector("#eq-right .st-scroll");
}

bool can_scroll() {
    return page.tab != TAB_MENU && (sticks::scrolls(words_part()) || sticks::scrolls(character_part()));
}

void scroll_page(float pixels) {
    if (page.tab != TAB_MENU) {
        sticks::scroll_by({words_part(), character_part()}, pixels);
    }
}

// The prompts in the keys and buttons of Holyland's Button Prompts setting (prompt_glyphs.hpp)
std::string prompts_rml() {
    using prompt_glyphs::input;
    using ui::PadButton;
    namespace g = prompt_glyphs;
    const bool keys = g::keys();
    const std::string up_down = keys ? g::key("Up") + g::key("Down") : g::button(PadButton::dpad_vertical);
    const std::string all_ways =
        keys ? g::key("Left") + g::key("Up") + g::key("Down") + g::key("Right")
             : g::button(PadButton::dpad_vertical) + g::button(PadButton::dpad_horizontal);
    const std::string move = prompt(all_ways, "Move");
    const std::string shoulders = input(PadButton::left_shoulder, "Q") + input(PadButton::right_shoulder, "E");
    const std::string turn_keys = keys ? g::bound_key(equipment_api->key_name(equipment_mod, "turn_left")) +
                                             g::bound_key(equipment_api->key_name(equipment_mod, "turn_right"))
                                       : g::button(PadButton::left_shoulder) + g::button(PadButton::right_shoulder);
    const std::string turn = turn_keys.empty() ? std::string() : prompt(turn_keys, "Turn");
    const std::string choose = input(PadButton::south, "Return");
    const std::string back_key = input(PadButton::east, "Escape");
    // (Esc: back to the main menu when the page was reached from it, else the page closes; the page's own key, when it
    // is bound to a key, closes it too)
    const char *leave = page.from_menu ? "Back" : "Close";
    std::string own = keys && !page.from_menu ? g::bound_key(equipment_api->key_name(equipment_mod, "open")) : "";
    const std::string scroll = !can_scroll() ? std::string()
                               : prompt(keys ? g::key("I") + g::key("K") : g::button(PadButton::right_stick), "Scroll");
    std::string close = scroll + prompt(back_key + own, leave);
    switch (page.tab) {
    case TAB_MENU:
        return prompt(up_down, "Move") + prompt(choose, "Choose") + prompt(back_key, "Close");
    case TAB_STATUS:
        return turn + close;
    case TAB_ITEMS:
        return move + prompt(shoulders, "Category") +
               (page.category == EQ_CATEGORY_KEYS ? std::string() : prompt(choose, "Use")) + scroll + prompt(back_key, leave);
    case TAB_MAGIC:
        return move + prompt(choose, "Cast") + close;
    case TAB_ARRANGE:
        return move + prompt(shoulders, "Category") + prompt(choose, "Show / Hide") + scroll + prompt(back_key, leave);
    default: {
        std::string text = details_below() ? std::string()
                                           : prompt(input(PadButton::west, "Space"), page.info_hidden ? "Show Text" : "Hide Text");
        if (page.mode == GRID) {
            return move + prompt(choose, "Equip") + text + turn + scroll + prompt(back_key, "Back");
        }
        return move + prompt(choose, "Choose") + text + turn + close;
    }
    }
}

void set_inner(const char *id, std::string &kept, const std::string &rml) {
    if (rml != kept) {
        kept = rml;
        if (Rml::Element *e = page.document->GetElementById(id)) {
            e->SetInnerRML(rml);
            if (e->GetId() == "eq-info") {
                e->SetScrollTop(0); // (a new item's words from their top)
            }
        }
    }
}

void write_page() {
    if (page.mode == GRID && grid_ready() && !page.grid_placed) {
        // the grid opens on what the box has
        page.grid_placed = true;
        page.cell = 0;
        for (int i = 0; i < page.gear.list_count; i++) {
            if (page.gear.list[i].value == grid_box()->value) {
                page.cell = i;
                break;
            }
        }
        page.scroll_wanted = true;
    }
    if (page.mode == GRID && grid_ready()) {
        page.cell = std::clamp(page.cell, 0, std::max(0, page.gear.list_count - 1));
    }
    page.box = std::clamp(page.box, 0, std::max(0, page.gear.box_count - 1));
    set_inner("eq-title", page.title_rml, tab_names[page.tab]);
    set_inner("prompts", page.prompts_rml, prompts_rml());
    page.document->SetClass("eq-status-page", page.tab == TAB_STATUS);
    page.document->SetClass("eq-menu-page", page.tab == TAB_MENU);
    if (page.tab == TAB_MENU) {
        page.document->SetClass("eq-below", false);
        set_inner("eq-below", page.below_rml, "");
        set_inner("eq-slot-line", page.slot_line_rml, "");
        set_inner("eq-left", page.left_rml, menu_left_rml());
        set_inner("eq-right", page.detail_rml, menu_status_rml());
        set_inner("eq-info", page.info_rml, "");
        for (int i = 0; i < MENU_LINES; i++) {
            if (Rml::Element *e = page.document->GetElementById("mm-line-" + std::to_string(i))) {
                e->SetClass("focused", i == page.menu_line);
            }
        }
        return;
    }
    bool below = page.tab == TAB_EQUIPMENT && details_below();
    page.document->SetClass("eq-below", below);
    page.document->SetClass("eq-grid-mode", page.mode == GRID);
    page.document->SetClass("eq-info-hidden", page.tab == TAB_EQUIPMENT && page.info_hidden && !below);
    if (!below) {
        set_inner("eq-below", page.below_rml, "");
    }
    // (the figure on the Equipment and Status pages; the focused item or spell, large, on the Items and Magic pages)
    page.document->SetClass("eq-use-page", is_use_page(page.tab));
    if (page.tab == TAB_STATUS) {
        set_inner("eq-slot-line", page.slot_line_rml, "");
        set_inner("eq-left", page.left_rml, status_left_rml());
        set_inner("eq-right", page.detail_rml, status_right_rml());
        set_inner("eq-info", page.info_rml, "");
        return;
    }
    if (is_use_page(page.tab)) {
        if (has_categories(page.tab)) {
            settle_category();
        }
        int count = int(shown_choices().size());
        use_cell() = std::clamp(use_cell(), 0, std::max(0, count - 1));
        set_inner("eq-slot-line", page.slot_line_rml,
                  has_categories(page.tab) ? std::string(category_names[current_category()]) : std::string("Cast a Spell"));
        set_inner("eq-left", page.left_rml, use_left_rml());
        set_inner("eq-right", page.detail_rml, use_right_rml());
        set_inner("eq-info", page.info_rml, showcase_rml());
        std::vector<int> choices = shown_choices();
        for (int i = 0; i < count; i++) {
            if (Rml::Element *e = page.document->GetElementById("eq-cell-" + std::to_string(i))) {
                e->SetClass("focused", i == use_cell());
                e->SetClass("listed", page.tab == TAB_ARRANGE && page.gear.list[choices[size_t(i)]].shown);
            }
        }
        return;
    }
    // (the left is written again only when what is in it changes, not when the focus moves: written again, the grid
    // would lose its scrolling. The focus is a class of the elements.)
    set_inner("eq-left", page.left_rml, page.mode == BOXES ? boxes_rml() : grid_rml());
    if (page.mode == BOXES) {
        for (int i = 0; i < page.gear.box_count; i++) {
            if (Rml::Element *e = page.document->GetElementById("eq-box-" + std::to_string(i))) {
                e->SetClass("focused", i == page.box);
            }
        }
    } else if (grid_ready()) {
        for (int i = 0; i < page.gear.list_count; i++) {
            if (Rml::Element *e = page.document->GetElementById("eq-cell-" + std::to_string(i))) {
                e->SetClass("focused", i == page.cell);
            }
        }
    }
    if (below) {
        set_inner("eq-info", page.info_rml, "");
        std::string rml = detail_below_rml();
        if (rml != page.below_rml) {
            set_inner("eq-below", page.below_rml, rml);
            if (Rml::Element *scroll = page.document->GetElementById("eb-scroll")) {
                scroll->SetScrollTop(0); // (a new item's description from its top)
            }
        }
    } else {
        set_inner("eq-info", page.info_rml, detail_item_rml());
    }
    set_inner("eq-right", page.detail_rml, detail_player_rml());
    set_inner("eq-slot-line", page.slot_line_rml, slot_line_rml());
}

// ---- What the page does -----------------------------------------------------------------------------------------------
void open_grid() {
    const EqItem *box = focused_box();
    if (box == nullptr) {
        equipment_sound(EQ_SOUND_REFUSED);
        return;
    }
    equipment_sound(EQ_SOUND_CHOOSE);
    page.mode = GRID;
    page.grid_box = page.box;
    page.grid_placed = false;
    page.cell = 0;
    equipment_ask_list(box->kind, box->slot);
}

void close_grid() {
    page.mode = BOXES;
    page.box = page.grid_box >= 0 ? page.grid_box : page.box;
    page.grid_box = -1;
    equipment_ask_list(-1, 0);
}

void choose_menu();

void choose() {
    if (page.tab == TAB_MENU) {
        choose_menu();
        return;
    }
    if (page.tab == TAB_STATUS) {
        return;
    }
    if (is_use_page(page.tab)) {
        use_focused();
        return;
    }
    if (page.mode == BOXES) {
        open_grid();
        return;
    }
    const EqItem *box = grid_box(), *choice = focused_choice();
    if (box == nullptr || choice == nullptr) {
        equipment_sound(EQ_SOUND_REFUSED);
        return;
    }
    equipment_sound(EQ_SOUND_CHOOSE);
    equipment_equip(box->kind, box->slot, choice->value);
    close_grid();
}

void show_tab(Tab tab) {
    if (tab == page.tab) {
        return;
    }
    if (page.mode == GRID) {
        close_grid();
    }
    page.tab = tab;
    page.scroll_wanted = true;
    equipment_show_status(uses_status(tab));
    equipment_sound(EQ_SOUND_MOVE);
}

void set_open(bool open) {
    if (open == page.open) {
        return;
    }
    if (!equipment_api->ui_set_open(equipment_mod, open)) {
        return; // (the player menu or another mod's page is open)
    }
    page.open = open;
    open_now.store(open);
    equipment_page_set_open(open);
    if (open) {
        page.document->Show();
        page.sticks.opened();
        page.scroll_key = 0;
        page.opened_ms = page.last_ms = SDL_GetTicks();
        opened_at_ms.store(page.opened_ms);
        page.yaw = 0.0f;
        page.mode = BOXES;
        equipment_show_status(uses_status(page.tab)); // (it opens on the page it was last left on)
        page.grid_box = -1;
        // (what each part was last given is forgotten: written again, the empty too, since the parts keep what they had
        // when the page was last open, and a part to be left empty would otherwise keep it)
        for (std::string *kept : {&page.left_rml, &page.detail_rml, &page.prompts_rml, &page.info_rml, &page.slot_line_rml,
                                  &page.title_rml, &page.showcase_rml, &page.below_rml}) {
            *kept = "\x01";
        }
    } else {
        page.document->Hide();
        picture_textures.clear(); // (made again from the pictures read when it opens: none left over at quitting)
        page.turning = 0;
        page.dragging = false;
        page.pad_held = -1;
        page.scroll_key = 0;
        equipment_ask_list(-1, 0);
        equipment_show_status(false);
    }
}

void back() {
    equipment_sound(EQ_SOUND_BACK);
    if (page.mode == GRID && page.tab == TAB_EQUIPMENT) {
        close_grid();
    } else if (page.tab != TAB_MENU && page.from_menu) {
        if (page.mode == GRID) {
            close_grid();
        }
        page.tab = TAB_MENU; // (as show_tab, without its sound)
        equipment_show_status(uses_status(TAB_MENU));
    } else {
        set_open(false);
    }
}

// The main menu again, on the Journal's line: the Journal's Back, when it was opened from here (on the menus' thread,
// once the Journal's page has closed)
void back_from_journal() {
    page.tab = TAB_MENU;
    page.from_menu = true;
    page.menu_line = 4;
    set_open(true);
}

void choose_menu() {
    const MenuLine &line = menu_lines[page.menu_line];
    switch (line.go) {
    case GO_PAGE:
        equipment_sound(EQ_SOUND_CHOOSE);
        page.from_menu = true;
        page.tab = line.tab; // (as show_tab, without its sound)
        page.mode = BOXES;
        page.grid_box = -1;
        page.scroll_wanted = true;
        equipment_show_status(uses_status(line.tab));
        break;
    case GO_JOURNAL: // (the journal mod's page in place of this one; its Back comes back here)
        equipment_sound(EQ_SOUND_CHOOSE);
        if (!journal_on()) {
            equipment_open_game_menu(EQ_GAME_RECOLLECTION); // (without that mod, the game's own Recollection)
            set_open(false);
        } else {
            set_open(false);
            if (!equipment_open_journal(back_from_journal)) {
                equipment_open_game_menu(EQ_GAME_RECOLLECTION);
            }
        }
        break;
    case GO_SYSTEM: // (the game's own menu, on its System line, once this page has closed)
        equipment_sound(EQ_SOUND_CHOOSE);
        equipment_open_game_menu(EQ_GAME_SYSTEM); // (first, so that no frame of play comes between the two)
        set_open(false);
        break;
    }
}

// The pointer: over a box or a choice focuses it, a click chooses it, a press on the figure holds it to turn it
class Pointer final : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event &event) override {
        for (Rml::Element *e = event.GetTargetElement(); e != nullptr; e = e->GetParentNode()) {
            if (event.GetId() == Rml::EventId::Mousedown && e->GetId() == "eq-middle" && !is_use_page(page.tab)) {
                page.dragging = true;
                return;
            }
            if (Rml::Variant *line = e->GetAttribute("data-line")) { // (the main menu's lines)
                if (page.tab == TAB_MENU) {
                    if (line->Get<int>() != page.menu_line) {
                        page.menu_line = line->Get<int>();
                        equipment_sound(EQ_SOUND_MOVE);
                    }
                    if (event.GetId() == Rml::EventId::Click) {
                        choose();
                    }
                }
                return;
            }
            if (Rml::Variant *tab = e->GetAttribute("data-tab")) {
                if (event.GetId() == Rml::EventId::Click) {
                    show_tab(Tab(tab->Get<int>()));
                }
                return;
            }
            if (Rml::Variant *category = e->GetAttribute("data-cat")) {
                if (event.GetId() == Rml::EventId::Click && has_categories(page.tab) &&
                    category->Get<int>() != current_category()) {
                    current_category() = category->Get<int>();
                    use_cell() = 0;
                    equipment_sound(EQ_SOUND_MOVE);
                }
                return;
            }
            Rml::Variant *box = e->GetAttribute("data-box");
            Rml::Variant *cell = e->GetAttribute("data-cell");
            if (box == nullptr && cell == nullptr) {
                continue;
            }
            if (is_use_page(page.tab)) { // (the Items and Magic pages' grid)
                if (cell == nullptr) {
                    return;
                }
                if (use_cell() != cell->Get<int>()) {
                    use_cell() = cell->Get<int>();
                    equipment_sound(EQ_SOUND_MOVE);
                }
                if (event.GetId() == Rml::EventId::Click) {
                    choose();
                }
                return;
            }
            int before = page.mode == BOXES ? page.box : page.cell;
            if (box != nullptr && page.mode == BOXES) {
                page.box = box->Get<int>();
            } else if (cell != nullptr && page.mode == GRID) {
                page.cell = cell->Get<int>();
            } else {
                return;
            }
            if ((page.mode == BOXES ? page.box : page.cell) != before) {
                equipment_sound(EQ_SOUND_MOVE);
            }
            if (event.GetId() == Rml::EventId::Click) {
                choose();
            }
            return;
        }
    }
};
Pointer pointer;

// A file of the mod's own (res/...), whole; "" when it cannot be read
std::string mod_file(const char *name) {
    std::string path = std::string(equipment_api->mod_folder(equipment_mod)) + "/res/" + name, text;
    if (FILE *f = std::fopen(path.c_str(), "rb")) {
        char buffer[4096];
        size_t got;
        while ((got = std::fread(buffer, 1, sizeof(buffer), f)) > 0) {
            text.append(buffer, got);
        }
        std::fclose(f);
    }
    return text;
}

void pad_direction(int button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_DPAD_UP: move(0, -1); break;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: move(0, 1); break;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: move(-1, 0); break;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: move(1, 0); break;
    default: break;
    }
}

} // namespace

namespace equipment_ui {

bool init(Rml::Context *context) {
    page.context = context;
    Rml::Factory::RegisterElementInstancer("kf4-figure", &figure_instancer);
    Rml::Factory::RegisterElementInstancer("kf4-picture", &picture_instancer);
    Rml::Factory::RegisterElementInstancer("kf4-panel", &panel_instancer);
    std::string rml = mod_file("equipment.rml"), rcss = mod_file("equipment.rcss");
    const std::string link = "<link type=\"text/rcss\" href=\"equipment.rcss\"/>";
    size_t at = rml.find(link);
    if (rml.empty() || rcss.empty() || at == std::string::npos) {
        equipment_log("res/equipment.rml or res/equipment.rcss is missing: no Equipment page");
        return false;
    }
    rml.replace(at, link.size(), "<style>\n" + rcss + "\n</style>");
    page.document = context->LoadDocumentFromMemory(rml, "equipment.rml");
    if (page.document == nullptr) {
        equipment_log("the Equipment page did not load");
        return false;
    }
    page.document->AddEventListener(Rml::EventId::Mouseover, &pointer);
    page.document->AddEventListener(Rml::EventId::Click, &pointer);
    page.document->AddEventListener(Rml::EventId::Mousedown, &pointer);
    page.document->SetClass("game-art", ui::game_menu_art_on_disc());
    page.document->Hide();
    return true;
}

bool is_open() {
    return page.open;
}

// (the journal mod, on the menus' thread, while its page is open: kf4_menus_* in plugin.cpp) the page a key of this
// mod opens (-1: none), and the page opened on it, once the journal's has closed
int key_page(const void *sdl_event) {
    static const struct {
        const char *key;
        Tab tab;
    } keys[] = {{"open", TAB_EQUIPMENT}, {"items", TAB_ITEMS}, {"magic", TAB_MAGIC}, {"arrange", TAB_ARRANGE},
                {"menu", TAB_MENU}};
    for (const auto &k : keys) {
        if (equipment_api->key_is(equipment_mod, k.key, sdl_event)) {
            return k.tab;
        }
    }
    return -1;
}

bool open_page(int tab) {
    if (page.document == nullptr || page.open || tab < 0 || tab >= TAB_COUNT || !equipment_in_play()) {
        return false;
    }
    EqGear &gear = page.gear;
    if (!equipment_gear_copy(&gear) || !gear.valid) {
        return false;
    }
    page.tab = Tab(tab);
    page.from_menu = tab == TAB_MENU;
    set_open(true);
    if (page.open) {
        equipment_sound(EQ_SOUND_MOVE);
    }
    return page.open;
}

void apply() {
    Request r;
    {
        std::lock_guard<std::mutex> held(request_lock);
        r = request;
        request = Request();
    }
    if (r.open && !page.open && page.document != nullptr) {
        EqGear &gear = page.gear;
        page.tab = r.tab;
        page.from_menu = r.from_menu;
        if (equipment_gear_copy(&gear) && gear.valid) {
            set_open(true);
            if (!r.quiet) {
                equipment_sound(EQ_SOUND_CHOOSE);
            }
        }
    }
    if (r.close && page.open) {
        set_open(false);
    }
    if (!page.open) {
        equipment_api->ui_set_open(equipment_mod, 0); // (asked for, but not opened after all: the menu is Holyland's again)
    }
}

void poll(bool menu_open) {
    bool asked = equipment_api->key_pressed(equipment_mod, "open") != 0;
    bool is_open = open_now.load();
    Tab tab = TAB_EQUIPMENT;
    bool from_menu = false;
    // the main menu: the game's menu button (the "replace_menu" setting: gear.c), or the mod's own key. (Asked while
    // it cannot open, it is kept a moment: the gear is read on the game's next frame.)
    static unsigned long long menu_wanted; // (the vblank: a slow PC gets as many of the game's frames for it)
    static bool quiet;
    const int menu_asked = equipment_menu_asked();
    if (menu_asked != 0 || equipment_api->key_pressed(equipment_mod, "menu") != 0) {
        menu_wanted = port_vblank_count();
        quiet = menu_asked == EQ_ASKED_BACK;
    }
    if (menu_wanted != 0 && !is_open) {
        if (port_vblank_count() - menu_wanted > 60) {
            menu_wanted = 0;
        } else {
            asked = true;
            tab = TAB_MENU;
            from_menu = true;
        }
    } else {
        menu_wanted = 0;
    }
    // (the Items and Magic pages' own keys, unbound unless the player binds them: open on that page)
    if (equipment_api->key_pressed(equipment_mod, "items") != 0 && !is_open) {
        asked = true;
        tab = TAB_ITEMS;
        from_menu = false;
    }
    if (equipment_api->key_pressed(equipment_mod, "magic") != 0 && !is_open) {
        asked = true;
        tab = TAB_MAGIC;
        from_menu = false;
    }
    if (equipment_api->key_pressed(equipment_mod, "arrange") != 0 && !is_open) {
        asked = true;
        tab = TAB_ARRANGE;
        from_menu = false;
    }
    if (!is_open && asked && !menu_open && equipment_in_play()) {
        // (the page is Holyland's to show from here: it draws the menus, and apply opens it there)
        if (equipment_gear_ready() && equipment_api->ui_set_open(equipment_mod, 1)) {
            std::lock_guard<std::mutex> held(request_lock);
            request.open = true;
            request.close = false;
            request.tab = tab;
            request.from_menu = from_menu;
            request.quiet = quiet && tab == TAB_MENU;
            menu_wanted = 0;
        }
    } else if (is_open && !equipment_in_play() && SDL_GetTicks() - opened_at_ms.load() > 500) {
        std::lock_guard<std::mutex> held(request_lock); // (play left: a map change, a load, the title)
        request.close = true;
    }
}

// The Journal mod's page in this one's place (its key pressed on a page here), its Back coming back to this page
void back_to_page() {
    equipment_gear_copy(&page.gear);
    set_open(true);
}

void open_journal_here() {
    set_open(false);
    if (equipment_open_journal(back_to_page)) {
        equipment_sound(EQ_SOUND_CHOOSE);
    } else {
        set_open(true); // (no journal mod, or it cannot open now)
        equipment_sound(EQ_SOUND_REFUSED);
    }
}

// The mod's page keys, as the player bound them (keys or controller buttons), while a page is open: each shows its
// page, or closes the menus when its page is the one showing; the Journal mod's key opens the Journal in this page's
// place. true when the input was one of them.
bool hotkey(const SDL_Event &e) {
    static const struct {
        const char *key;
        Tab tab;
    } keys[] = {{"open", TAB_EQUIPMENT}, {"items", TAB_ITEMS}, {"magic", TAB_MAGIC}, {"arrange", TAB_ARRANGE},
                {"menu", TAB_MENU}};
    for (const auto &k : keys) {
        if (equipment_api->key_is(equipment_mod, k.key, &e)) {
            if (page.tab == k.tab) {
                equipment_sound(EQ_SOUND_BACK);
                set_open(false);
            } else {
                if (k.tab == TAB_MENU) {
                    page.from_menu = true; // (the pages' Back then comes back to it)
                }
                show_tab(k.tab);
            }
            return true;
        }
    }
    if (equipment_journal_key_is(&e)) {
        open_journal_here();
        return true;
    }
    return false;
}

bool event(const SDL_Event &e, float pixels_per_unit) {
    if (!page.open) {
        return false;
    }
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        SDL_Scancode key = e.key.scancode;
        if (key == SDL_SCANCODE_F11) {
            return false;
        }
        if (has_categories(page.tab) && (key == SDL_SCANCODE_Q || key == SDL_SCANCODE_E)) {
            if (!e.key.repeat) { // (the Items page's categories: Q and E, before E as the page's own key)
                step_category(key == SDL_SCANCODE_Q ? -1 : 1);
            }
        } else if (hotkey(e)) {
            // (a page's own key, or the Journal's)
        } else if (key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_BACKSPACE) {
            if (!e.key.repeat) {
                back();
            }
        } else if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_W) {
            move(0, -1);
        } else if (key == SDL_SCANCODE_DOWN || key == SDL_SCANCODE_S) {
            move(0, 1);
        } else if (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_A) {
            move(-1, 0);
        } else if (key == SDL_SCANCODE_RIGHT || key == SDL_SCANCODE_D) {
            move(1, 0);
        } else if (!e.key.repeat && (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER || key == SDL_SCANCODE_F)) {
            choose();
        } else if (!e.key.repeat && key == SDL_SCANCODE_SPACE) { // (the game's Square)
            toggle_info();
        } else if (key == SDL_SCANCODE_PAGEUP || key == SDL_SCANCODE_PAGEDOWN) {
            scroll_page((key == SDL_SCANCODE_PAGEUP ? -200.0f : 200.0f) * page.context->GetDensityIndependentPixelRatio());
        } else if (key == SDL_SCANCODE_I || key == SDL_SCANCODE_K) { // (the port's keys for the right stick)
            page.scroll_key = key == SDL_SCANCODE_I ? -1 : 1;
        } else if (key != SDL_SCANCODE_UNKNOWN && key == turn_key("turn_left")) {
            page.turning = 1;
        } else if (key != SDL_SCANCODE_UNKNOWN && key == turn_key("turn_right")) {
            page.turning = -1;
        }
        return true;
    }
    case SDL_EVENT_KEY_UP:
        if (e.key.scancode != SDL_SCANCODE_UNKNOWN &&
            (e.key.scancode == turn_key("turn_left") || e.key.scancode == turn_key("turn_right"))) {
            page.turning = 0;
        }
        if (e.key.scancode == SDL_SCANCODE_I || e.key.scancode == SDL_SCANCODE_K) {
            page.scroll_key = 0;
        }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (hotkey(e)) { // (a page's key the player bound to a controller button)
            return true;
        }
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_EAST:
            back();
            break;
        case SDL_GAMEPAD_BUTTON_START:
            equipment_sound(EQ_SOUND_BACK);
            set_open(false);
            break;
        case SDL_GAMEPAD_BUTTON_SOUTH:
            choose();
            break;
        case SDL_GAMEPAD_BUTTON_WEST: // (Square: the words over the figure)
            toggle_info();
            break;
        case SDL_GAMEPAD_BUTTON_NORTH: // (Triangle, the game's menu button: the main menu closes)
            if (page.tab == TAB_MENU) {
                equipment_sound(EQ_SOUND_BACK);
                set_open(false);
            }
            break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: // (the Items page's categories; elsewhere they turn the figure)
            if (has_categories(page.tab)) {
                step_category(-1);
            } else {
                page.turning = 1;
            }
            break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
            if (has_categories(page.tab)) {
                step_category(1);
            } else {
                page.turning = -1;
            }
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
            pad_direction(e.gbutton.button);
            page.pad_held = e.gbutton.button;
            page.pad_next_ms = SDL_GetTicks() + 350;
            break;
        default:
            break;
        }
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (page.sticks.axis(e.gaxis) == sticks::Sticks::DIRECTION) { // (the left stick: as the d-pad)
            page.pad_held = page.sticks.direction();
            if (page.pad_held >= 0) {
                pad_direction(page.pad_held);
                page.pad_next_ms = SDL_GetTicks() + 350;
            }
        }
        return true;
    case SDL_EVENT_GAMEPAD_REMOVED:
        page.sticks = sticks::Sticks();
        page.pad_held = -1;
        page.turning = 0;
        return false;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || e.gbutton.button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) {
            page.turning = 0;
        }
        if (e.gbutton.button == page.pad_held) {
            page.pad_held = -1;
        }
        return true;
    case SDL_EVENT_MOUSE_MOTION:
        page.context->ProcessMouseMove(int(e.motion.x * pixels_per_unit), int(e.motion.y * pixels_per_unit), 0);
        if (page.dragging) {
            page.yaw -= e.motion.xrel * 0.012f;
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        page.context->ProcessMouseMove(int(e.button.x * pixels_per_unit), int(e.button.y * pixels_per_unit), 0);
        if (e.button.button == SDL_BUTTON_RIGHT) {
            back();
        } else if (e.button.button == SDL_BUTTON_LEFT) {
            page.context->ProcessMouseButtonDown(0, 0);
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) {
            page.dragging = false;
            page.context->ProcessMouseButtonUp(0, 0);
        }
        return true;
    case SDL_EVENT_MOUSE_WHEEL:
        page.context->ProcessMouseWheel(Rml::Vector2f(0.0f, float(-e.wheel.y)), 0);
        return true;
    default:
        return false;
    }
}

void before_update(int width, int height) {
    (void)width, (void)height;
    uint64_t now = SDL_GetTicks();
    float seconds = std::min(float(now - page.last_ms) / 1000.0f, 0.1f);
    page.last_ms = now;
    // (over the game's own menu, about to leave: its backdrop is dark already)
    if (Rml::Element *shade = page.document->GetElementById("shade")) {
        shade->SetProperty(Rml::PropertyId::Visibility,
                           Rml::Property(equipment_over_menu() ? Rml::Style::Visibility::Hidden : Rml::Style::Visibility::Visible));
    }
    page.yaw += float(page.turning) * 2.5f * seconds;
    page.yaw = std::remainder(page.yaw, 2.0f * 3.1415927f);
    if (page.pad_held >= 0 && now >= page.pad_next_ms) {
        pad_direction(page.pad_held);
        page.pad_next_ms = now + 110;
    }
    if (float way = std::clamp(page.sticks.scroll + float(page.scroll_key), -1.0f, 1.0f); way != 0.0f) {
        // (whole pixels, what is left over kept for the next picture: a slow scroll moves at high frame rates too)
        page.scroll_part += way * 320.0f * page.context->GetDensityIndependentPixelRatio() * seconds;
        float whole = std::trunc(page.scroll_part);
        page.scroll_part -= whole;
        if (whole != 0.0f) {
            scroll_page(whole);
        }
    } else {
        page.scroll_part = 0.0f;
    }
    static EqGear gear; // (large: not on the stack)
    if (equipment_gear_copy(&gear) && gear.valid) {
        page.gear = gear;
    }
    // the list the page shows, for the game's thread: the Items or Magic page's, or the open box's grid
    if (page.tab == TAB_ITEMS) {
        equipment_ask_list(EQK_ITEM, 0);
    } else if (page.tab == TAB_MAGIC) {
        equipment_ask_list(EQK_CAST, 0);
    } else if (page.tab == TAB_ARRANGE) {
        equipment_ask_list(EQK_ARRANGE, 0);
    } else if (page.tab == TAB_MENU) {
        equipment_ask_list(-1, 0);
    } else if (page.tab == TAB_EQUIPMENT && page.mode == GRID && grid_box() != nullptr) {
        equipment_ask_list(grid_box()->kind, grid_box()->slot);
    } else {
        equipment_ask_list(-1, 0);
    }
    // what is focused, for the game's thread: its description, and (choosing) the player with it
    const EqItem *focused = page.tab == TAB_STATUS || page.tab == TAB_MENU           ? nullptr
                            : is_use_page(page.tab)                          ? focused_use()
                            : page.mode == GRID                               ? focused_choice()
                                                                              : focused_box();
    if (focused != nullptr) {
        equipment_set_focus(focused->kind, focused->value, page.tab == TAB_EQUIPMENT && page.mode == GRID);
    } else {
        equipment_set_focus(-1, 0, false);
    }
    write_page();
    // the main menu's focused button, its alpha swinging between 80 and 128 as the game's (MenuSprite_PulseYellow: 0.8 a
    // frame at 60, a second each way)
    if (page.tab == TAB_MENU) {
        float phase = std::fmod(float(now - page.opened_ms) / 1000.0f, 2.0f);
        float alpha = 80.0f + 48.0f * (phase < 1.0f ? phase : 2.0f - phase);
        if (Rml::Element *lit = page.document->GetElementById("mm-lit-" + std::to_string(page.menu_line))) {
            lit->SetProperty(Rml::PropertyId::Opacity, Rml::Property(alpha / 128.0f, Rml::Unit::NUMBER));
        }
    }
}

void after_update(int width, int height) {
    (void)width, (void)height;
    bool use_page = is_use_page(page.tab);
    if (page.scroll_wanted && (use_page || page.mode == GRID)) {
        page.scroll_wanted = false;
        int cell = use_page ? use_cell() : page.cell;
        if (Rml::Element *e = page.document->GetElementById("eq-cell-" + std::to_string(cell))) {
            Rml::Element *cell = e;
            cell->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest));
        }
    }
    // the figure wanted at the element's size: the focused choice's, or the focused box's
    FigureElement *element = figure_element;
    if (element == nullptr || use_page || page.tab == TAB_MENU) { // (no figure on the Items, Magic and menu pages)
        return;
    }
    const EqItem *shown = page.tab == TAB_STATUS || page.tab == TAB_MENU ? nullptr
                          : page.mode == GRID                               ? focused_choice()
                                                                            : focused_box();
    if (page.tab == TAB_EQUIPMENT && page.mode == GRID && shown == nullptr) {
        shown = grid_box();
    }
    const EqFigureSpec &spec = shown != nullptr ? shown->figure : page.gear.now;
    int frame = int(float(SDL_GetTicks() - page.opened_ms) / 1000.0f * FIGURE_FRAMES_PER_SECOND);
    figure::want(spec, frame, page.yaw, element->pixel_width(), element->pixel_height());
}

} // namespace equipment_ui

// The journal mod's page (journal.h), in the player menu's RmlUi context (api->ui_context), laid out as the equipment
// mod's pages: three tabs (Bestiary, Recollection, Chronicle) beside the title, a list on the left, the entry in the
// middle (its model in a box the game draws into, its words under it) and on the right its numbers (the Bestiary) or
// the words heard (the Recollection).
//
// - Bestiary: the mods' journal.json entries (port_journal_entries), "???" until one of the type was seen; the
//   numbers from the game's param/chr.prm (Journal_TypeStats), the kills from the per-save record.
// - People: the Recollection's people met (pages 1 to 49 of messages 3000 on), their model (chr.prm record 100 +
//   the page), their description and the lines heard, from the game's own texts (a text mod's included).
// - Chronicle: page 0's entries read, by their titles.
//
// Opened by the journal's key in play (mod.json's "open"), closed by it, Esc or the controller's Circle. On the
// menus' thread (HL_EVENT_UI_*: plugin.cpp).
#include <SDL3/SDL.h>

#include <RmlUi/Core.h>
#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/MeshUtilities.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "journal_ui.hpp"
#include "panel.hpp"
#include "sticks.hpp"

// The page's shade over the world (#j-shade): as the player menu's (kf4.rcss #shade, as the equipment mod has it),
// with a hole where the model's box is once the game darkens that itself (the model is drawn there, under the page)
class ShadeElement final : public Rml::Element {
public:
    explicit ShadeElement(const Rml::String &tag) : Rml::Element(tag) {}

    // the hole, in the context's pixels; empty: none
    void set_hole(Rml::Vector2f at, Rml::Vector2f size) {
        if (at != hole_at_ || size != hole_size_) {
            hole_at_ = at, hole_size_ = size;
            geometry_ = Rml::Geometry();
        }
    }

protected:
    void OnRender() override {
        Rml::RenderManager *render = GetRenderManager();
        Rml::Vector2f size = GetBox().GetSize(Rml::BoxArea::Border);
        if (render == nullptr || size.x <= 0 || size.y <= 0) {
            return;
        }
        Rml::Vector2f at = GetAbsoluteOffset(Rml::BoxArea::Border);
        if (!geometry_ || size != size_) {
            size_ = size;
            // (equipment.rcss's #shade: vertical-gradient(#00000058 #00000078))
            const float top = 0x58 / 255.0f, bottom = 0x78 / 255.0f;
            std::vector<float> xs = {0, size.x}, ys = {0, size.y};
            bool hole = hole_size_.x > 1 && hole_size_.y > 1;
            if (hole) {
                Rml::Vector2f h0 = hole_at_ - at, h1 = h0 + hole_size_;
                xs = {0, std::clamp(h0.x, 0.0f, size.x), std::clamp(h1.x, 0.0f, size.x), size.x};
                ys = {0, std::clamp(h0.y, 0.0f, size.y), std::clamp(h1.y, 0.0f, size.y), size.y};
            }
            int n = int(xs.size());
            Rml::Mesh mesh;
            for (float y : ys) {
                float a = top + (bottom - top) * y / size.y;
                for (float x : xs) {
                    Rml::Vertex v;
                    v.position = Rml::Vector2f(x, y);
                    v.colour = Rml::ColourbPremultiplied(0, 0, 0, Rml::byte(a * 255.0f + 0.5f));
                    v.tex_coord = Rml::Vector2f(0, 0);
                    mesh.vertices.push_back(v);
                }
            }
            for (int j = 0; j + 1 < n; j++) {
                for (int i = 0; i + 1 < n; i++) {
                    if (hole && i == 1 && j == 1) {
                        continue;
                    }
                    int a = j * n + i, b = a + 1, c = a + n, d = c + 1;
                    mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
                }
            }
            geometry_ = render->MakeGeometry(std::move(mesh));
        }
        geometry_.Render(at);
    }

private:
    Rml::Geometry geometry_;
    Rml::Vector2f size_, hole_at_, hole_size_;
};

// Holyland's Arachnophobia puppy (puppy_picture.h, made from res/puppy.png), in place of a spider's model:
// <jr-puppy/>, the picture whole in the element's box, standing on its foot and centred, in the game's tint for that
// spider (set_tint: not the image-color property, which a plugin on Windows reads back as transparent). Holyland's
// menu draws only its own pictures and textures a mod makes, so the texture is made from the compiled-in pixels.
#include "puppy_picture.h"

class PuppyElement final : public Rml::Element {
public:
    explicit PuppyElement(const Rml::String &tag) : Rml::Element(tag) {}

    void set_tint(Rml::Colourb tint) {
        tint_ = tint;
    }

protected:
    void OnRender() override {
        Rml::RenderManager *render = GetRenderManager();
        const Rml::ComputedValues &computed = GetComputedValues();
        Rml::Vector2f box = GetBox().GetSize(Rml::BoxArea::Content);
        if (render == nullptr || box.x <= 1 || box.y <= 1 || computed.opacity() <= 0.0f) {
            return;
        }
        if (!texture_) {
            texture_ = render->MakeCallbackTexture([](const Rml::CallbackTextureInterface &maker) {
                return maker.GenerateTexture(Rml::Span<const Rml::byte>(puppy_rgba, sizeof(puppy_rgba)),
                                             Rml::Vector2i(PUPPY_WIDTH, PUPPY_HEIGHT));
            });
        }
        float scale = std::min(box.x / PUPPY_WIDTH, box.y / PUPPY_HEIGHT);
        Rml::Vector2f size(PUPPY_WIDTH * scale, PUPPY_HEIGHT * scale);
        Rml::ColourbPremultiplied colour = tint_.ToPremultiplied(computed.opacity());
        if (!geometry_ || size != size_ || colour != colour_) {
            size_ = size, colour_ = colour;
            Rml::Mesh mesh;
            Rml::MeshUtilities::GenerateQuad(mesh, Rml::Vector2f(0, 0), size, colour, Rml::Vector2f(0, 0),
                                             Rml::Vector2f(1, 1));
            geometry_ = render->MakeGeometry(std::move(mesh));
        }
        Rml::Vector2f at = GetAbsoluteOffset(Rml::BoxArea::Content) +
                           Rml::Vector2f((box.x - size.x) * 0.5f, box.y - size.y);
        geometry_.Render(at, texture_);
    }

private:
    Rml::CallbackTexture texture_;
    Rml::Geometry geometry_;
    Rml::Vector2f size_;
    Rml::ColourbPremultiplied colour_;
    Rml::Colourb tint_{255, 255, 255, 255};
};

extern "C" {
#include "journal.h"
#include "port/platform.h"
int port_arachnophobia(void); // (port/host.h) Holyland's Arachnophobia mode is on
}
#include "prompt_glyphs.hpp"

int journal_menus_key_page(const void *sdl_event); // (menus_link.cpp)
int journal_menus_open_page(int page);

namespace ui {
bool game_menu_art_on_disc(); // (Holyland's player menu: the disc has the game's own menu art)
}

namespace {

enum Tab { BESTIARY, PEOPLE, CHRONICLE, TAB_COUNT };
const char *const tab_names[TAB_COUNT] = {"Bestiary", "Recollection", "Chronicle"};

struct Row {
    std::string label;   // as listed
    std::string number;  // "12." for the bestiary
    bool known = true;   // false: "???"
    int key = -1;        // the bestiary's entry index, a page, or a chronicle message id
    bool found = true;   // found in this game (not only shown by "show everything"): what the counts count
    bool heading = false;
    std::vector<int> pages; // People: the person's Recollection pages (one a place they are met), in order;
                            // Chronicle: the subject's parts, message ids in order
    int parts_found = 0;    // Chronicle: how many of them this game has read
};

struct Journal {
    Rml::Context *context = nullptr;
    Rml::ElementDocument *document = nullptr;
    bool open = false;
    Tab tab = BESTIARY;
    int focus[TAB_COUNT] = {0, 0, 0};
    std::vector<Row> rows;
    std::string tabs_rml, list_rml, text_rml, side_rml, progress_rml, prompts_rml;
    bool scroll_wanted = true;
    bool pad = false;
    // the model's turn: held left / right turn it, else it turns slowly by itself
    float yaw = 0.0f;
    int turning = 0;
    uint64_t last_ms = 0;
    int pad_held = -1;
    uint64_t pad_next_ms = 0;
    sticks::Sticks sticks;
    int scroll_key = 0;       // -1, 0, 1: I or K held
    float scroll_part = 0.0f; // of a pixel, left over
    bool dragging = false;    // the model's box held with the left mouse button
    // tuning the models (T, with the "Model Tuning Keys" setting): the shown model's PortJournalTune changed by keys
    bool tuning = false;
    bool motion_pending = false; // an animation step asked: its result saved once the game has taken it
    bool save_failed = false;
    const char *test_keys = nullptr; // (testing: KF4_JOURNAL_TUNE's keys still to press)
    void (*back_to)(void) = nullptr;  // opened from another mod's menu (kf4_journal_open): its Back goes back there
    unsigned box_frames_asked = 0;    // PortJournalView.box_frames when the model's box was last not shown
};
Journal journal;

void escaped(std::string &out, std::string_view text) {
    for (char c : text) {
        switch (c) {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        default:
            out += c;
        }
    }
}

// Text with its line breaks as spaces (the game's own breaks are for its narrow boxes), in paragraphs at blank lines
void paragraphs(std::string &out, std::string_view text, const char *cls = nullptr) {
    std::string para;
    auto flush = [&] {
        if (!para.empty()) {
            out += cls ? std::string("<p class=\"") + cls + "\">" : "<p>";
            escaped(out, para);
            out += "</p>";
            para.clear();
        }
    };
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (c == '\n') {
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                flush();
                i++;
            } else if (!para.empty() && para.back() != ' ') {
                para += ' ';
            }
        } else {
            para += c;
        }
    }
    flush();
}

std::string game_text(int id) {
    char buffer[4096];
    if (Journal_GetText(id, buffer, sizeof(buffer)) < 0) {
        return {};
    }
    return buffer;
}

// ---- The lists -------------------------------------------------------------------------------------------------------
const int PAGE_FIRST = 3000; // MSG_RECOLLECTION_FIRST: page p's messages are 3000 + 50 p on, its name 3000 + 50 p + 49

// The "show everything" setting (journal_show_all()): every entry as if seen, killed, met and heard. Only what the
// page shows: the record kept per save, and the completion it counts, are the player's own.
bool seen(int type) {
    return journal_show_all() || port_bestiary.seen[type] != 0;
}
int page_met(int page) {
    return journal_show_all() ? 3 : Journal_PageMet(page);
}
bool heard(int page, int entry) {
    return journal_show_all() || Journal_Heard(page, entry);
}

void list_bestiary() {
    const PortBestiaryEntry *entries = nullptr;
    int count = port_journal_entries(&entries);
    for (int i = 0; i < count; i++) {
        Row row;
        row.number = std::to_string(i + 1) + ".";
        row.known = seen(entries[i].type);
        row.label = row.known ? entries[i].name : "???";
        row.key = i;
        journal.rows.push_back(row);
    }
}

void list_people() {
    // journal.json's order first, then any page it leaves out
    const int *order = nullptr;
    int ordered = port_journal_people(&order);
    std::vector<int> pages(order, order + ordered);
    for (int page = 1; page < 50; page++) {
        if (std::find(pages.begin(), pages.end(), page) == pages.end()) {
            pages.push_back(page);
        }
    }
    // one row a person: the pages with the same name (met in two places) together, the row's page (its model and
    // description) the last of them met
    for (int page : pages) {
        if (!page_met(page)) {
            continue;
        }
        std::string name = game_text(PAGE_FIRST + page * 50 + 49);
        if (name.empty()) {
            continue;
        }
        bool said = false; // (a page with a name and nothing else is no one met: the unused Gosaku)
        for (int entry = 0; entry < 49 && !said; entry++) {
            said = game_text(PAGE_FIRST + page * 50 + entry).find_first_not_of(" .\n") != std::string::npos;
        }
        if (!said) {
            continue;
        }
        auto same = std::find_if(journal.rows.begin(), journal.rows.end(), [&](const Row &r) { return r.label == name; });
        if (same == journal.rows.end()) {
            Row row;
            row.label = name;
            row.found = false;
            journal.rows.push_back(row);
            same = journal.rows.end() - 1;
        }
        same->pages.push_back(page);
        same->key = page;
        same->found = same->found || Journal_PageMet(page) != 0;
    }
}

// A chronicle page's subject: its title without the part's number ("Land of Calamity 3", US "Cursed Land, 3-6")
std::string chronicle_subject(const std::string &title) {
    size_t end = title.size();
    while (end > 0 && (std::isdigit((unsigned char)title[end - 1]) || title[end - 1] == '-')) {
        end--;
    }
    while (end > 0 && (title[end - 1] == ' ' || title[end - 1] == ',')) {
        end--;
    }
    return end > 0 ? title.substr(0, end) : title;
}

// One row a subject, its parts (message ids, in order) in Row::pages; listed once one part is read. The game marks a
// part read when it is shown, wherever that is, so the parts can come in any order: the page shows the missing
// ones as gaps.
void list_chronicle() {
    std::vector<Row> subjects;
    for (int entry = 3; entry < 49; entry++) {
        std::string text = game_text(PAGE_FIRST + entry);
        std::string title = text.substr(0, text.find('\n'));
        if (text.empty() || title.find_first_not_of(". ") == std::string::npos) {
            continue; // ("...": a message the game leaves empty)
        }
        std::string subject = chronicle_subject(title);
        if (subjects.empty() || subjects.back().label != subject) {
            Row row;
            row.label = subject;
            row.key = PAGE_FIRST + entry;
            row.found = false;
            row.known = false;
            subjects.push_back(row);
        }
        Row &row = subjects.back();
        row.pages.push_back(PAGE_FIRST + entry);
        if (heard(0, entry)) {
            row.known = true; // (listed)
        }
        if (Journal_Heard(0, entry)) {
            row.found = true;
            row.parts_found++;
        }
    }
    for (Row &row : subjects) {
        if (row.known) {
            journal.rows.push_back(row);
        }
    }
}

void list_rows() {
    journal.rows.clear();
    if (journal.tab == BESTIARY) {
        list_bestiary();
    } else if (journal.tab == PEOPLE) {
        list_people();
    } else {
        list_chronicle();
    }
    int &focus = journal.focus[journal.tab];
    focus = std::clamp(focus, 0, std::max(0, int(journal.rows.size()) - 1));
}

const Row *focused_row() {
    int focus = journal.focus[journal.tab];
    return focus >= 0 && focus < int(journal.rows.size()) ? &journal.rows[size_t(focus)] : nullptr;
}

// ---- The page, as RML ------------------------------------------------------------------------------------------------
std::string tabs_rml() {
    std::string out;
    for (int t = 0; t < TAB_COUNT; t++) {
        out += "<jtab data-jtab=\"" + std::to_string(t) + "\"";
        out += t == journal.tab ? " class=\"selected\">" : ">";
        out += tab_names[t];
        out += "</jtab>";
    }
    return out;
}

std::string list_rml() {
    std::string out;
    for (size_t i = 0; i < journal.rows.size(); i++) {
        const Row &row = journal.rows[i];
        out += "<entry id=\"j-row-" + std::to_string(i) + "\" data-jrow=\"" + std::to_string(i) + "\" class=\"";
        out += int(i) == journal.focus[journal.tab] ? "focused " : "";
        out += row.known ? "" : "unknown";
        out += "\">";
        if (!row.number.empty()) {
            out += "<number>" + row.number + "</number>";
        }
        out += "<name>";
        escaped(out, row.label);
        out += "</name></entry>";
    }
    if (journal.rows.empty()) {
        out += journal.tab == BESTIARY   ? "<entry class=\"unknown\"><name>No entries</name></entry>"
               : journal.tab == PEOPLE ? "<entry class=\"unknown\"><name>No one met yet</name></entry>"
                                       : "<entry class=\"unknown\"><name>Nothing read yet</name></entry>";
    }
    return out;
}

const char *resist_word(int v, const char **cls) {
    if (v >= 100) {
        *cls = "immune";
        return "Immune";
    }
    if (v >= 50) {
        *cls = "strong";
        return "Resists";
    }
    if (v > 0) {
        *cls = "strong";
        return "Resists a little";
    }
    if (v == 0) {
        *cls = "";
        return "Normal";
    }
    if (v > -50) {
        *cls = "weak";
        return "Weak";
    }
    *cls = "weak";
    return "Very weak";
}

void stat(std::string &out, const char *label, const std::string &value, const char *cls = "") {
    out += std::string("<stat class=\"") + cls + "\"><label>";
    escaped(out, label);
    out += "</label><value>";
    escaped(out, value);
    out += "</value></stat>";
}

std::string item_name(int item) {
    char buffer[128];
    if (Journal_ItemName(item, buffer, sizeof(buffer)) <= 0) {
        return "Item " + std::to_string(item);
    }
    return buffer;
}

void bestiary_page(std::string &text, std::string &side) {
    const Row *row = focused_row();
    const PortBestiaryEntry *entries = nullptr;
    int count = port_journal_entries(&entries);
    if (row == nullptr || row->key < 0 || row->key >= count) {
        return;
    }
    const PortBestiaryEntry &entry = entries[row->key];
    int kills = port_bestiary.killed[entry.type];
    if (!row->known) {
        text += "<h2>?\?\?</h2><p class=\"dim\">Not yet encountered.</p>";
        return;
    }
    // met (a blow landed either way) but none killed yet: its name and model only
    bool learned = kills > 0 || journal_show_all();
    text += "<h2>";
    escaped(text, entry.name);
    text += "</h2>";
    if (!learned) {
        text += "<p class=\"dim\">Not yet defeated.</p>";
    } else if (entry.text[0]) {
        paragraphs(text, entry.text);
    } else {
        text += "<p class=\"dim\">No description yet.</p>";
    }
    // (name_jp is kept for the workbook: the page's fonts have no Japanese)

    JournalStats stats;
    Journal_TypeStats(entry.type, &stats);
    const std::string hidden = "?\?\?";
    stat(side, "Life Points", learned ? std::to_string(stats.hp) : hidden);
    stat(side, "Experience", learned ? std::to_string(stats.exp) : hidden);
    stat(side, "Gold", learned ? std::to_string(stats.gold) : hidden);
    static const char *const elements[9] = {"Slash", "Hit", "Stab", "Fire", "Earth", "Wind", "Water", "Light", "Dark"};
    // Offense: the most it deals of each damage type it attacks with (journal_offense.json), before the player's
    // defense; once killed, as the defenses
    int deals[9] = {};
    bool offense = port_journal_offense(entry.type, deals) != 0;
    int offense_rows = 0;
    for (int i = 0; i < 9; i++) {
        offense_rows += deals[i] > 0;
    }
    if (offense) {
        side += "<group>Offense</group>";
        if (!learned) {
            stat(side, hidden.c_str(), "", "sub");
        } else if (offense_rows == 0) {
            stat(side, "None", "", "sub");
        }
        for (int i = 0; learned && i < 9; i++) {
            if (deals[i] > 0) {
                stat(side, elements[i], std::to_string(deals[i]), "sub");
            }
        }
    }
    // Defense: only those that are not Normal, so the panel fits without scrolling
    bool compact = learned;
    side += "<group>Defense</group>";
    int shown = 0;
    for (int i = 0; i < 9; i++) {
        const char *cls = "";
        const char *word = learned ? resist_word(stats.resist[i], &cls) : hidden.c_str();
        if (compact && stats.resist[i] == 0) {
            continue;
        }
        stat(side, elements[i], word, (std::string("sub ") + cls).c_str());
        shown++;
    }
    if (shown == 0) {
        stat(side, "All Normal", "", "sub");
    }
    side += "<group>Drops</group>";
    bool any = !learned;
    if (!learned) {
        stat(side, hidden.c_str(), "", "sub"); // (not even how many it has)
    }
    for (int i = 0; learned && i < 2; i++) {
        if (stats.drop[i] >= 0 && stats.chance[i] > 0) {
            any = true;
            bool known = (port_bestiary.dropped[entry.type] & (1 << i)) != 0 || journal_show_all();
            stat(side, known ? item_name(stats.drop[i]).c_str() : "???",
                 known ? std::to_string(stats.chance[i]) + "%" : "", "sub");
        }
    }
    if (!any) {
        stat(side, "None", "", "sub");
    }
    stat(side, "Number killed", std::to_string(kills), "killed"); // (at the foot of the panel, as the completion)
}

void people_page(std::string &text, std::string &side) {
    const Row *row = focused_row();
    if (row == nullptr) {
        return;
    }
    int page = row->key;
    int first = PAGE_FIRST + page * 50;
    text += "<h2>";
    escaped(text, row->label);
    text += "</h2>";
    int shown = std::clamp(page_met(page), 1, 3);
    std::string about = game_text(first + shown - 1);
    while (about.empty() && --shown >= 1) { // (show everything: the furthest description the person has)
        about = game_text(first + shown - 1);
    }
    if (!about.empty()) {
        paragraphs(text, about);
    }
    // the words heard on each of the person's pages, a line said in both places once
    bool any = false;
    std::vector<std::string> said;
    for (int each : row->pages) {
        for (int entry = 3; entry < 49; entry++) {
            if (!heard(each, entry)) {
                continue;
            }
            std::string line = game_text(PAGE_FIRST + each * 50 + entry);
            if (line.empty() || std::find(said.begin(), said.end(), line) != said.end()) {
                continue;
            }
            said.push_back(line);
            if (!any) {
                side += "<group class=\"first\">Words Heard</group>";
                any = true;
            }
            paragraphs(side, line, "line");
        }
    }
    if (!any) {
        side += "<group class=\"first\">Words Heard</group><p class=\"dim\">Nothing heard yet.</p>";
    }
}

void chronicle_page(std::string &text) {
    const Row *row = focused_row();
    if (row == nullptr) {
        // the region summaries head the chronicle
        return;
    }
    // each part read in its place, a part not yet read as a gap (the parts can be found in any order)
    text += "<h2>";
    escaped(text, row->label);
    text += "</h2>";
    for (int id : row->pages) {
        if (!heard(0, id - PAGE_FIRST)) {
            text += "<p class=\"dim\">?\?\?</p>";
            continue;
        }
        std::string page = game_text(id);
        size_t title_end = page.find('\n');
        if (title_end != std::string::npos) {
            paragraphs(text, std::string_view(page).substr(title_end + 1));
        }
    }
}

void prompt(std::string &out, const std::string &keys, const char *what) {
    out += "<prompt>" + keys;
    out += what;
    out += "</prompt>";
}

// What the right stick, and I and K, scroll: the entry's words, then those on the right, where longer than their room
bool can_scroll() {
    return sticks::scrolls(journal.document->GetElementById("j-text")) ||
           sticks::scrolls(journal.document->GetElementById("j-side"));
}

// The prompts in the keys and buttons of Holyland's Button Prompts setting (prompt_glyphs.hpp)
std::string prompts_rml() {
    using prompt_glyphs::input;
    using ui::PadButton;
    namespace g = prompt_glyphs;
    const bool keys = g::keys();
    std::string out;
    prompt(out, keys ? g::key("Up") + g::key("Down") : g::button(PadButton::dpad_vertical), "Choose");
    if (journal.rows.size() > 10) {
        prompt(out, input(PadButton::left_trigger, "PageUp") + input(PadButton::right_trigger, "PageDown"), "Jump");
    }
    if (journal.tab != CHRONICLE) {
        prompt(out, keys ? g::key("Left") + g::key("Right") : g::button(PadButton::dpad_horizontal), "Turn");
    }
    prompt(out, input(PadButton::left_shoulder, "Q") + input(PadButton::right_shoulder, "E"), "Tabs");
    if (can_scroll()) {
        prompt(out, keys ? g::key("I") + g::key("K") : g::button(PadButton::right_stick), "Scroll");
    }
    if (journal_tuning_keys() && journal.tab != CHRONICLE) { // (the tuning is the keyboard's alone)
        prompt(out, g::key("T"), journal.tuning ? "End Tuning" : "Tune");
    }
    prompt(out, input(PadButton::east, "Escape"), "Back");
    return out;
}

std::string progress_rml() {
    if (journal.tab == BESTIARY) {
        const PortBestiaryEntry *entries = nullptr;
        int count = port_journal_entries(&entries), seen = 0;
        for (int i = 0; i < count; i++) {
            seen += port_bestiary.killed[entries[i].type] != 0; // (complete: one killed, all learned)
        }
        char text[64];
        std::snprintf(text, sizeof(text), "Completion %.1f%%", count > 0 ? 100.0 * seen / count : 0.0);
        return text;
    }
    size_t found = size_t(std::count_if(journal.rows.begin(), journal.rows.end(), [](const Row &r) { return r.found; }));
    if (journal.tab == PEOPLE) {
        return std::to_string(found) + (found == 1 ? " person met" : " people met");
    }
    int parts = 0, read = 0;
    for (const Row &r : journal.rows) {
        parts += int(r.pages.size());
        read += r.parts_found;
    }
    (void)parts;
    return std::to_string(read) + (read == 1 ? " page read" : " pages read");
}

void set_part(const char *id, std::string &last, std::string now) {
    if (now == last) {
        return;
    }
    if (Rml::Element *part = journal.document->GetElementById(id)) {
        part->SetInnerRML(now);
        if (part->GetId() == "j-text" || part->GetId() == "j-side") {
            part->SetScrollTop(0); // (another entry's words from their top)
        }
    }
    last = std::move(now);
}

void set_class(const char *id, const char *cls, bool on) {
    if (Rml::Element *part = journal.document->GetElementById(id)) {
        part->SetClass(cls, on);
    }
}

// Holyland's Arachnophobia mode draws its puppy in a spider's place, tinted for each spider (game/arachnophobia.c):
// true with the spider's tint when `type` is a spider's and the mode is on
bool puppy_tint(int type, Rml::Colourb *tint) {
    if (!port_arachnophobia()) {
        return false;
    }
    switch (type) {
    case 6: *tint = Rml::Colourb(255, 255, 255); return true;   // the Spider
    case 151: *tint = Rml::Colourb(120, 160, 255); return true; // the Blue Spider: a blue puppy
    case 7: *tint = Rml::Colourb(255, 255, 255); return true;   // the Giant Spider
    default: return false;
    }
}

// The chr.prm type whose model the focused entry shows, -1: none
int shown_type() {
    const Row *row = focused_row();
    const PortBestiaryEntry *entries = nullptr;
    int count = port_journal_entries(&entries);
    if (journal.tab == BESTIARY && row != nullptr && row->known && row->key >= 0 && row->key < count) {
        return entries[row->key].type;
    }
    if (journal.tab == PEOPLE && row != nullptr) {
        return 100 + row->key; // (the person of Recollection page p is chr.prm record 100 + p: kfiv-decomp's docs)
    }
    return -1;
}

const PortBestiaryEntry *row_entry() {
    const Row *row = focused_row();
    const PortBestiaryEntry *entries = nullptr;
    int count = port_journal_entries(&entries);
    return row != nullptr && row->key >= 0 && row->key < count ? &entries[row->key] : nullptr;
}

float entry_zoom() {
    const Row *row = focused_row();
    const PortBestiaryEntry *entries = nullptr;
    int count = port_journal_entries(&entries);
    if (journal.tab == BESTIARY && row != nullptr && row->key >= 0 && row->key < count) {
        return entries[row->key].zoom > 0.05f ? entries[row->key].zoom : 1.0f;
    }
    return 1.0f;
}

// ---- Tuning the models (T, with the "Model Tuning Keys" setting) -----------------------------------------------------
std::string fixed(float value, int places, bool sign = false) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), sign ? "%+.*f" : "%.*f", places, double(value));
    return buffer;
}

// The tuning's box, in place of the entry's words
void tuning_page(std::string &text) {
    int type = shown_type();
    const PortJournalTune *t = port_journal_tune(type);
    text += "<h2>Tuning</h2>";
    if (t == nullptr) {
        text += "<p class=\"dim\">No model here.</p>";
        return;
    }
    const PortJournalView &view = port_journal_view;
    std::string line = "Type " + std::to_string(type) + ". Size " + fixed(t->zoom, 2) + " (sheet " +
                       fixed(entry_zoom(), 2) + "), across " + fixed(t->x, 3, true) + ", up " + fixed(t->y, 3, true) +
                       ", tilt " + fixed(t->tilt, 0) + "\xc2\xb0, facing " + fixed(t->turn, 0) + "\xc2\xb0" +
                       (t->hold ? " (held)" : "") + ", animation " + std::to_string(view.motion_position + 1) + " of " +
                       std::to_string(view.motion_count) + " (slot " + std::to_string(view.motion_now) + ").";
    text += "<p>";
    escaped(text, line);
    text += "</p><p class=\"dim\">";
    escaped(text, "J L across, I K up and down, - = size, Y H tilt (as if looking down), [ ] animation, G hold the "
                  "facing seen now (no turning at all; G again to turn it), Delete back to the defaults; Shift for "
                  "small steps. T ends tuning.");
    text += "</p><p class=\"dim\">";
    escaped(text, journal.save_failed ? std::string("Could not save to ") + port_journal_tune_path()
                                      : std::string("Saved as you go, to ") + port_journal_tune_path());
    text += "</p>";
}

// The facing seen now kept as the entry's own (its turn), the page's turn back to 0
void keep_facing(PortJournalTune &t) {
    float turn = std::fmod(t.turn + journal.yaw * 180.0f / 3.1415927f, 360.0f);
    t.turn = turn > 180.0f ? turn - 360.0f : turn < -180.0f ? turn + 360.0f : turn;
    journal.yaw = 0.0f;
}

// A tuning key: true when it was one
bool tune_key(SDL_Scancode key, SDL_Keymod mod) {
    int type = shown_type();
    PortJournalTune *t = port_journal_tune(type);
    if (t == nullptr) {
        return false;
    }
    bool fine = (mod & SDL_KMOD_SHIFT) != 0;
    float move = fine ? 0.005f : 0.02f, grow = fine ? 1.01f : 1.05f, lean = fine ? 1.0f : 5.0f;
    switch (key) {
    case SDL_SCANCODE_J:
        t->x -= move;
        break;
    case SDL_SCANCODE_L:
        t->x += move;
        break;
    case SDL_SCANCODE_I:
        t->y += move;
        break;
    case SDL_SCANCODE_K:
        t->y -= move;
        break;
    case SDL_SCANCODE_MINUS:
    case SDL_SCANCODE_KP_MINUS:
        t->zoom = std::max(0.1f, t->zoom / grow);
        break;
    case SDL_SCANCODE_EQUALS:
    case SDL_SCANCODE_KP_PLUS:
        t->zoom = std::min(10.0f, t->zoom * grow);
        break;
    case SDL_SCANCODE_Y:
        t->tilt = std::min(90.0f, t->tilt + lean);
        break;
    case SDL_SCANCODE_H:
        t->tilt = std::max(-90.0f, t->tilt - lean);
        break;
    case SDL_SCANCODE_LEFTBRACKET:
    case SDL_SCANCODE_RIGHTBRACKET:
        port_journal_view.motion_step = key == SDL_SCANCODE_LEFTBRACKET ? -1 : 1;
        journal.motion_pending = true;
        return true; // (saved once the game has taken the step)
    case SDL_SCANCODE_G: // hold the facing seen now, no turning by itself; again: turn again
        t->hold = !t->hold;
        if (t->hold) {
            keep_facing(*t);
        }
        break;
    case SDL_SCANCODE_DELETE:
        port_journal_tune_reset(type);
        journal.yaw = 0.0f;
        break;
    default:
        return false;
    }
    t->set = 1;
    journal.save_failed = !port_journal_tune_save();
    return true;
}

void write_page() {
    list_rows();
    std::string text, side;
    if (journal.tab == BESTIARY) {
        bestiary_page(text, side);
    } else if (journal.tab == PEOPLE) {
        people_page(text, side);
    } else {
        chronicle_page(text);
    }
    if (!journal_tuning_keys()) {
        journal.tuning = false;
    }
    if (journal.tuning && journal.tab != CHRONICLE) {
        text.clear();
        tuning_page(text);
    }
    bool model = journal.tab == BESTIARY || journal.tab == PEOPLE; // (a person's model: chr.prm record 100 + their page)
    set_class("j-stage", "hidden", !model);
    set_class("j-text", "full", !model);
    set_class("j-detail", "hidden", !model);
    set_part("tabs", journal.tabs_rml, tabs_rml());
    set_part("j-list", journal.list_rml, list_rml());
    set_part("j-text", journal.text_rml, text);
    set_part("j-side", journal.side_rml, side);
    set_part("j-progress", journal.progress_rml, progress_rml());
    set_part("prompts", journal.prompts_rml, prompts_rml());
}

// ---- Moving about ----------------------------------------------------------------------------------------------------
// The game's menu sounds, played on its thread (take_sound)
enum Sound { CHOOSE, MOVE, BACK };
std::atomic<int> sound_wanted{-1};

void sound(Sound which) {
    sound_wanted.store(which);
}

void move_focus(int step) {
    int count = int(journal.rows.size());
    if (count == 0) {
        return;
    }
    int &focus = journal.focus[journal.tab];
    int before = focus;
    if (step == 1 || step == -1) {
        focus = (focus + step + count) % count;
    } else { // (a page at a time stops at the ends)
        focus = std::clamp(focus + step, 0, count - 1);
    }
    if (focus == before) {
        return;
    }
    sound(MOVE);
    journal.scroll_wanted = true;
    journal.yaw = 0.0f; // (the next model at its own facing)
}

void change_tab(int step) {
    journal.tab = Tab((journal.tab + step + TAB_COUNT) % TAB_COUNT);
    journal.scroll_wanted = true;
    journal.yaw = 0.0f;
    sound(MOVE);
}

// A direction of the d-pad or the left stick (SDL_GamepadButton) pressed, or let go
void pad_press(int button) {
    if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
        journal.pad_held = button == SDL_GAMEPAD_BUTTON_DPAD_UP ? 0 : 1;
        journal.pad_next_ms = SDL_GetTicks() + 350;
        move_focus(journal.pad_held == 0 ? -1 : 1);
    } else {
        journal.turning = button == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? 1 : -1;
    }
}

bool is_journal_key(const SDL_Event &e) {
    return journal_api->key_is(journal_mod, "open", &e) != 0;
}

class Pointer final : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event &event) override {
        if (event.GetId() != Rml::EventId::Mousedown || event.GetParameter<int>("button", 0) != 0) {
            return;
        }
        journal.pad = false;
        for (Rml::Element *e = event.GetTargetElement(); e != nullptr; e = e->GetParentNode()) {
            if (e->GetId() == "j-stage") { // (the model's box: dragged to turn it)
                journal.dragging = true;
                return;
            }
            if (Rml::Variant *v = e->GetAttribute("data-jrow")) {
                if (journal.focus[journal.tab] != v->Get<int>()) {
                    journal.focus[journal.tab] = v->Get<int>();
                    sound(MOVE);
                    journal.yaw = 0.0f; // (the next model at its own facing, as with the keys)
                }
                return;
            }
            if (Rml::Variant *v = e->GetAttribute("data-jtab")) {
                if (journal.tab != Tab(v->Get<int>())) {
                    journal.tab = Tab(v->Get<int>());
                    journal.yaw = 0.0f;
                    journal.scroll_wanted = true;
                    sound(MOVE);
                }
                return;
            }
        }
    }
};
Pointer pointer;

// What poll asked for, for apply on the menus' thread (Holyland asks HL_EVENT_UI_POLL from its pictures' thread as well
// as the menus', and RmlUi is not to be used from two threads at once: its fonts and documents were damaged)
std::mutex request_lock;
bool request_open, request_close;
std::atomic<bool> open_now{false}; // journal.open, for poll

void set_open(bool open) {
    if (open == journal.open) {
        return;
    }
    if (!journal_api->ui_set_open(journal_mod, open)) {
        return; // (the player menu or another mod's page is open)
    }
    journal.open = open;
    open_now.store(open);
    // (the game gets no input meanwhile: port_overlay_holds_input asks port_player_ui_open, which counts the journal)
    port_journal_view.active = open;
    if (open) {
        journal.box_frames_asked = port_journal_view.box_frames; // (the shade whole until the game draws the box)
        journal.document->Show();
        journal.scroll_wanted = true;
        journal.last_ms = SDL_GetTicks();
        journal.sticks.opened();
        journal.tabs_rml.clear(); // (written again: the record may have changed)
        journal.list_rml.clear();
        journal.text_rml.clear();
        journal.side_rml.clear();
    } else {
        journal.back_to = nullptr; // (closed any way but Back: nowhere to go back to)
        journal.document->Hide();
        journal.turning = 0;
        journal.pad_held = -1;
        journal.scroll_key = 0;
        journal.dragging = false;
        port_journal_view.type = -1;
    }
}

// Back: closed, and the menu it was opened from (kf4_journal_open) opened again in its place
void go_back() {
    void (*back_to)(void) = journal.back_to;
    sound(BACK);
    set_open(false);
    if (back_to != nullptr && !journal.open) {
        back_to();
    }
}

} // namespace

// ---- The player menu's side ------------------------------------------------------------------------------------------
namespace journal_ui {

// A file of the mod's own (res/journal.rml ...), whole; "" when it cannot be read
std::string mod_file(const char *name) {
    std::string path = std::string(journal_api->mod_folder(journal_mod)) + "/res/" + name, text;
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

bool init(Rml::Context *context) {
    journal.context = context;
    // the page from the mod's folder, its own style sheet put in it (the menu's kf4.rcss and corner pictures are the
    // menu's own, found by the menu's file interface by their names, as from its own documents)
    std::string rml = mod_file("journal.rml"), rcss = mod_file("journal.rcss");
    const std::string link = "<link type=\"text/rcss\" href=\"journal.rcss\"/>";
    size_t at = rml.find(link);
    if (rml.empty() || rcss.empty() || at == std::string::npos) {
        journal_log("res/journal.rml or res/journal.rcss is missing: no journal");
        return false;
    }
    rml.replace(at, link.size(), "<style>\n" + rcss + "\n</style>");
    static Rml::ElementInstancerGeneric<panel::PanelElement> panel_instancer;
    static Rml::ElementInstancerGeneric<ShadeElement> shade_instancer;
    static Rml::ElementInstancerGeneric<PuppyElement> puppy_instancer;
    Rml::Factory::RegisterElementInstancer("jr-puppy", &puppy_instancer);
    Rml::Factory::RegisterElementInstancer("jr-shade", &shade_instancer);
    Rml::Factory::RegisterElementInstancer("jr-panel", &panel_instancer); // (the framed boxes' dark panels)
    journal.document = context->LoadDocumentFromMemory(rml, "journal.rml");
    if (journal.document == nullptr) {
        std::fprintf(stderr, "[ui] the journal's page did not load\n");
        return false;
    }
    journal.document->AddEventListener(Rml::EventId::Mousedown, &pointer);
    // the window's wisps of ice from the game's own menu art when the disc has it, as the menu's (kf4.rcss: body.game-art)
    journal.document->SetClass("game-art", ui::game_menu_art_on_disc());
    journal.document->Hide();
    return true;
}

bool is_open() {
    return journal.open;
}

int take_sound() {
    return sound_wanted.exchange(-1);
}

bool open_from(void (*back)(void)) {
    if (journal.document == nullptr || journal.open || !Journal_InPlay()) {
        return false;
    }
    set_open(true);
    if (!journal.open) {
        return false;
    }
    journal.back_to = back;
    return true;
}

void close() {
    set_open(false);
}

// Each picture, before the menu decides whether it draws: the key pressed in play opens the page. (No RmlUi here:
// Holyland asks from its pictures' thread too. What is asked for is done by apply, on the menus' thread.)
void poll(bool menu_open) {
    bool asked = journal_api->key_pressed(journal_mod, "open") != 0;
    bool is_open = open_now.load();
    // KF4_JOURNAL_CLOSE=VBLANK (testing): closed at that vblank, as Esc closes it
    static const char *test_close = std::getenv("KF4_JOURNAL_CLOSE");
    if (test_close != nullptr && is_open && port_vblank_count() >= std::strtoull(test_close, nullptr, 10)) {
        test_close = nullptr;
        std::lock_guard<std::mutex> held(request_lock);
        request_close = true;
    }
    // KF4_JOURNAL_OPEN=TAB[:ENTRY]@VBLANK (testing, with KF4_OVERLAY_SHOT): opened on that tab and entry at that vblank
    static const char *test = std::getenv("KF4_JOURNAL_OPEN");
    const char *at = test != nullptr ? std::strchr(test, '@') : nullptr;
    if (test != nullptr && Journal_InPlay() && !is_open &&
        (at == nullptr || port_vblank_count() >= std::strtoull(at + 1, nullptr, 10))) {
        journal.tab = Tab(std::clamp(std::atoi(test), 0, TAB_COUNT - 1));
        const char *colon = std::strchr(test, ':');
        journal.focus[journal.tab] = colon ? std::atoi(colon + 1) : 0;
        if (const char *keys = std::getenv("KF4_JOURNAL_TUNE")) { // (testing: opened tuning, those keys pressed)
            journal.tuning = true;
            journal.test_keys = keys; // (j l i k - = y h [ ] g, x: Delete; one a picture)
        }
        test = nullptr;
        asked = true;
    }
    if (!is_open && asked && !menu_open && Journal_InPlay()) {
        // (the page is Holyland's to show from here: it draws the menus, and apply opens it there)
        if (journal_api->ui_set_open(journal_mod, 1)) {
            std::lock_guard<std::mutex> held(request_lock);
            request_open = true;
            request_close = false;
        }
    } else if (is_open && !Journal_InPlay()) {
        std::lock_guard<std::mutex> held(request_lock); // (play left: a map change, a load, the title)
        request_close = true;
    }
}

void apply() {
    bool open, closing;
    {
        std::lock_guard<std::mutex> held(request_lock);
        open = request_open;
        closing = request_close;
        request_open = request_close = false;
    }
    if (open && !journal.open && journal.document != nullptr && Journal_InPlay()) {
        sound(CHOOSE);
        set_open(true);
    }
    if (closing && journal.open) {
        set_open(false);
    }
    if (!journal.open) {
        journal_api->ui_set_open(journal_mod, 0); // (asked for, but not opened after all: the menu is Holyland's again)
    }
}

// A Modern Menus page's key (menus_link.cpp), pressed on the journal's page: the journal closes, and that page opens in
// its place. true when the input was one.
bool menus_key(const SDL_Event &e) {
    int page = journal_menus_key_page(&e);
    if (page < 0) {
        return false;
    }
    set_open(false);
    if (!journal_menus_open_page(page)) {
        set_open(true); // (it could not open now: the journal stays)
    }
    return true;
}

bool event(const SDL_Event &e, float pixels_per_unit) {
    if (!journal.open) {
        return false;
    }
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN: {
        SDL_Scancode key = e.key.scancode;
        journal.pad = false;
        if (key == SDL_SCANCODE_F11) {
            return false;
        }
        if (key == SDL_SCANCODE_T && !e.key.repeat && journal_tuning_keys() && journal.tab != CHRONICLE) {
            journal.tuning = !journal.tuning;
            journal.yaw = 0.0f;
            return true;
        }
        if (journal.tuning && journal.tab != CHRONICLE && tune_key(key, e.key.mod)) {
            return true;
        }
        if (key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_BACKSPACE) {
            go_back();
        } else if (is_journal_key(e)) {
            sound(BACK);
            set_open(false);
        } else if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_W) {
            move_focus(-1);
        } else if (key == SDL_SCANCODE_DOWN || key == SDL_SCANCODE_S) {
            move_focus(1);
        } else if (key == SDL_SCANCODE_PAGEUP) {
            move_focus(-10);
        } else if (key == SDL_SCANCODE_PAGEDOWN) {
            move_focus(10);
        } else if (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_A) {
            journal.turning = 1; // (the view goes round to the left: the model turns the other way)
        } else if (key == SDL_SCANCODE_RIGHT || key == SDL_SCANCODE_D) {
            journal.turning = -1;
        } else if (!e.key.repeat && (key == SDL_SCANCODE_Q || (key == SDL_SCANCODE_TAB && (e.key.mod & SDL_KMOD_SHIFT)))) {
            change_tab(-1);
        } else if (!e.key.repeat && (key == SDL_SCANCODE_E || key == SDL_SCANCODE_TAB)) {
            change_tab(1);
        } else if (!menus_key(e) && (key == SDL_SCANCODE_I || key == SDL_SCANCODE_K)) {
            // (a Modern Menus page's key, as the player bound it; else the port's keys for the right stick)
            journal.scroll_key = key == SDL_SCANCODE_I ? -1 : 1;
        }
        return true;
    }
    case SDL_EVENT_KEY_UP:
        if (e.key.scancode == SDL_SCANCODE_I || e.key.scancode == SDL_SCANCODE_K) {
            journal.scroll_key = 0;
        }
        if (e.key.scancode == SDL_SCANCODE_LEFT || e.key.scancode == SDL_SCANCODE_A ||
            e.key.scancode == SDL_SCANCODE_RIGHT || e.key.scancode == SDL_SCANCODE_D) {
            journal.turning = 0;
        }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        journal.pad = true;
        if (menus_key(e)) { // (a Modern Menus page's key the player bound to a controller button)
            return true;
        }
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_EAST:
            go_back();
            break;
        case SDL_GAMEPAD_BUTTON_START:
            sound(BACK);
            set_open(false);
            break;
        case SDL_GAMEPAD_BUTTON_DPAD_UP:
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN:
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT:
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:
            pad_press(e.gbutton.button);
            break;
        case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
            change_tab(-1);
            break;
        case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
            change_tab(1);
            break;
        default:
            break;
        }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
            journal.turning = 0;
        }
        if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
            journal.pad_held = -1;
        }
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        switch (journal.sticks.axis(e.gaxis)) {
        case sticks::Sticks::DIRECTION: // (the left stick: as the d-pad)
            journal.pad = true;
            journal.pad_held = -1;
            journal.turning = 0;
            if (journal.sticks.direction() >= 0) {
                pad_press(journal.sticks.direction());
            }
            break;
        case sticks::Sticks::LEFT_TRIGGER: move_focus(-10); break; // (as Page Up and Page Down)
        case sticks::Sticks::RIGHT_TRIGGER: move_focus(10); break;
        case sticks::Sticks::NOTHING: break;
        }
        return true;
    case SDL_EVENT_GAMEPAD_REMOVED:
        journal.sticks = sticks::Sticks();
        journal.pad_held = -1;
        journal.turning = 0;
        return false;
    case SDL_EVENT_MOUSE_MOTION:
        journal.context->ProcessMouseMove(int(e.motion.x * pixels_per_unit), int(e.motion.y * pixels_per_unit), 0);
        if (journal.dragging) {
            journal.yaw -= e.motion.xrel * 0.012f;
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        journal.context->ProcessMouseMove(int(e.button.x * pixels_per_unit), int(e.button.y * pixels_per_unit), 0);
        if (e.button.button == SDL_BUTTON_RIGHT) {
            go_back();
        } else if (e.button.button == SDL_BUTTON_LEFT) {
            journal.context->ProcessMouseButtonDown(0, 0);
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) {
            journal.dragging = false;
            journal.context->ProcessMouseButtonUp(0, 0);
        }
        return true;
    case SDL_EVENT_MOUSE_WHEEL:
        journal.context->ProcessMouseWheel(Rml::Vector2f(0.0f, float(-e.wheel.y)), 0);
        return true;
    default:
        return false;
    }
}

// Each picture the page is open: written, and after RmlUi's layout the model's window told to the game
void before_update(int width, int height) {
    uint64_t now = SDL_GetTicks();
    float seconds = std::min(float(now - journal.last_ms) / 1000.0f, 0.1f);
    journal.last_ms = now;
    // (a model held to its facing does not turn)
    const PortJournalTune *held = port_journal_tune(shown_type());
    bool spins = held == nullptr || !held->hold;
    if (spins && journal.dragging) {
        // (the mouse turns it)
    } else if (spins) { // (a held model keeps its facing: no turning, by itself or by the keys)
        journal.yaw += journal.turning != 0 ? float(journal.turning) * 2.5f * seconds
                                            : 0.4f * seconds;
    } else {
        journal.yaw = 0.0f;
    }
    journal.yaw = std::remainder(journal.yaw, 2.0f * 3.1415927f); // (kept within a turn either way)
    if (journal.pad_held >= 0 && now >= journal.pad_next_ms) {
        move_focus(journal.pad_held == 0 ? -1 : 1);
        journal.pad_next_ms = now + 85;
    }
    if (float way = std::clamp(journal.sticks.scroll + float(journal.scroll_key), -1.0f, 1.0f); way != 0.0f) {
        // (whole pixels, what is left over kept for the next picture: a slow scroll moves at high frame rates too)
        journal.scroll_part += way * 320.0f * journal.context->GetDensityIndependentPixelRatio() * seconds;
        float whole = std::trunc(journal.scroll_part);
        journal.scroll_part -= whole;
        if (whole != 0.0f) {
            sticks::scroll_by({journal.document->GetElementById("j-text"), journal.document->GetElementById("j-side")}, whole);
        }
    } else {
        journal.scroll_part = 0.0f;
    }
    if (journal.test_keys != nullptr && *journal.test_keys && !journal.motion_pending) {
        static const char from[] = "jlik-=yh[]gx";
        static const SDL_Scancode to[] = {SDL_SCANCODE_J, SDL_SCANCODE_L, SDL_SCANCODE_I, SDL_SCANCODE_K,
                                          SDL_SCANCODE_MINUS, SDL_SCANCODE_EQUALS, SDL_SCANCODE_Y, SDL_SCANCODE_H,
                                          SDL_SCANCODE_LEFTBRACKET, SDL_SCANCODE_RIGHTBRACKET, SDL_SCANCODE_G,
                                          SDL_SCANCODE_DELETE};
        if (const char *at = std::strchr(from, *journal.test_keys++)) {
            tune_key(to[at - from], SDL_KMOD_NONE);
        }
    }
    (void)width, (void)height;
    write_page();
}

void after_update(int width, int height) {
    if (journal.scroll_wanted) {
        journal.scroll_wanted = false;
        std::string id = "j-row-" + std::to_string(journal.focus[journal.tab]);
        if (Rml::Element *row = journal.document->GetElementById(id)) {
            row->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest));
        }
    }
    PortJournalView &view = port_journal_view;
    view.type = shown_type();
    PortJournalTune *tune = port_journal_tune(view.type);
    if (journal.motion_pending && view.motion_step == 0 && tune != nullptr) {
        journal.motion_pending = false; // (the game took the step: the animation it plays now is the tuning's)
        tune->motion = view.motion_now;
        tune->set = 1;
        journal.save_failed = !port_journal_tune_save();
    }
    const float degree = 3.1415927f / 180.0f;
    view.zoom = entry_zoom() * (tune ? tune->zoom : 1.0f);
    view.light_map = view.light_block = -1;
    view.tint[0] = view.tint[1] = view.tint[2] = 1.0f;
    if (journal.tab == BESTIARY && row_entry() != nullptr) {
        view.light_map = row_entry()->light_map;
        view.light_block = row_entry()->light_block;
    }
    if (journal.tab == PEOPLE && view.type >= 100) {
        port_journal_person_light(view.type - 100, &view.light_map, &view.light_block, view.tint);
    }
    view.x = tune ? tune->x : 0.0f;
    view.y = tune ? tune->y : 0.0f;
    view.tilt = tune ? tune->tilt * degree : 0.0f;
    view.motion = tune ? tune->motion : -1;
    view.yaw = journal.yaw + (tune ? tune->turn * degree : 0.0f);
    view.window_aspect = height > 0 ? float(width) / float(height) : 4.0f / 3.0f;
    // Arachnophobia: no spider's model; the box stays (the game darkens it) and the puppy stands in it
    Rml::Colourb tint;
    bool puppy_shown = puppy_tint(view.type, &tint);
    if (puppy_shown) {
        view.type = -1;
    }
    if (Rml::Element *puppy = journal.document->GetElementById("j-puppy")) {
        if (puppy_shown && puppy->GetTagName() == "jr-puppy") {
            static_cast<PuppyElement *>(puppy)->set_tint(tint);
        }
        puppy->SetClass("hidden", !puppy_shown);
    }
    view.window_shown = 0;
    Rml::Vector2f hole_at, hole_size; // (the shade's hole: none until the game darkens the box itself)
    if (Rml::Element *window = journal.document->GetElementById("j-model")) {
        Rml::Vector2f at = window->GetAbsoluteOffset(Rml::BoxArea::Padding);
        Rml::Vector2f size = window->GetBox().GetSize(Rml::BoxArea::Padding);
        if (width > 0 && height > 0 && size.x > 0 && size.y > 0 && window->IsVisible(true)) {
            view.window_shown = 1;
            // (the box the game has drawn for a couple of frames since it was asked: its pictures are shown)
            if (view.box_frames >= journal.box_frames_asked + 2) {
                hole_at = at, hole_size = size;
            }
            view.x0 = at.x / float(width);
            view.y0 = at.y / float(height);
            view.x1 = (at.x + size.x) / float(width);
            view.y1 = (at.y + size.y) / float(height);
        }
    }
    if (!view.window_shown) {
        journal.box_frames_asked = view.box_frames; // (no box: the next one shown waits for the game's)
    }
    if (auto *shade = dynamic_cast<ShadeElement *>(journal.document->GetElementById("j-shade"))) {
        shade->set_hole(hole_at, hole_size);
    }
}

} // namespace journal_ui

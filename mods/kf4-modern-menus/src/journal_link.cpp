// The journal mod's page (kf4-journal), reached through the functions its plugin exports for this mod:
// - kf4_journal_open: the page opens as the journal's own key opens it, and its Back calls `back` (the main menu
//   again, or the page it was opened from);
// - kf4_journal_key_is: whether an input is the journal's key, as the player bound it.
// 0 when the journal mod is not loaded (or is older than these).
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#include <link.h>

#include <cstring>
#include <string>
#endif

namespace {

void *journal_symbol(const char *name) {
#ifdef _WIN32
    if (HMODULE journal = GetModuleHandleA("journal.dll")) {
        return reinterpret_cast<void *>(GetProcAddress(journal, name));
    }
    return nullptr;
#else
    // (Holyland loads each plugin by its path with RTLD_LOCAL: the journal's is found among the loaded objects by
    // its file name, then asked for by that path, already loaded)
    std::string path;
    dl_iterate_phdr(
        [](dl_phdr_info *info, size_t, void *found) {
            const char *name = info->dlpi_name != nullptr ? info->dlpi_name : "";
            size_t length = std::strlen(name);
            if (length >= 11 && std::strcmp(name + length - 11, "/journal.so") == 0) {
                *static_cast<std::string *>(found) = name;
                return 1;
            }
            return 0;
        },
        &path);
    void *journal = path.empty() ? nullptr : dlopen(path.c_str(), RTLD_NOW | RTLD_NOLOAD);
    return journal != nullptr ? dlsym(journal, name) : nullptr;
#endif
}

} // namespace

extern "C" int equipment_open_journal(void (*back)(void)) {
    using Open = int (*)(void (*)(void));
    static Open open;
    if (open == nullptr) {
        open = reinterpret_cast<Open>(journal_symbol("kf4_journal_open"));
    }
    return open != nullptr ? open(back) : 0;
}

extern "C" int equipment_journal_key_is(const void *sdl_event) {
    using KeyIs = int (*)(const void *);
    static KeyIs key_is;
    static bool looked;
    if (!looked) { // (once: the journal's plugin is loaded before the pages are used, or not at all)
        looked = true;
        key_is = reinterpret_cast<KeyIs>(journal_symbol("kf4_journal_key_is"));
    }
    return key_is != nullptr ? key_is(sdl_event) : 0;
}

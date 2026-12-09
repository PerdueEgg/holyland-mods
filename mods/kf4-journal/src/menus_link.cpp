// The Modern Menus mod's pages (kf4-modern-menus), reached through the functions its plugin exports for this mod, so
// that its page keys work on the journal's page too: kf4_menus_key_page, the page an input opens (-1: none), and
// kf4_menus_open_page, that page opened. -1 and 0 when the mod is not loaded (or is older than these).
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

void *menus_symbol(const char *name) {
#ifdef _WIN32
    if (HMODULE menus = GetModuleHandleA("modern_menus.dll")) {
        return reinterpret_cast<void *>(GetProcAddress(menus, name));
    }
    return nullptr;
#else
    // (Holyland loads each plugin by its path with RTLD_LOCAL: found among the loaded objects by its file name)
    std::string path;
    dl_iterate_phdr(
        [](dl_phdr_info *info, size_t, void *found) {
            const char *name = info->dlpi_name != nullptr ? info->dlpi_name : "";
            size_t length = std::strlen(name);
            if (length >= 16 && std::strcmp(name + length - 16, "/modern_menus.so") == 0) {
                *static_cast<std::string *>(found) = name;
                return 1;
            }
            return 0;
        },
        &path);
    void *menus = path.empty() ? nullptr : dlopen(path.c_str(), RTLD_NOW | RTLD_NOLOAD);
    return menus != nullptr ? dlsym(menus, name) : nullptr;
#endif
}

} // namespace

int journal_menus_key_page(const void *sdl_event) {
    using KeyPage = int (*)(const void *);
    static KeyPage key_page;
    static bool looked;
    if (!looked) {
        looked = true;
        key_page = reinterpret_cast<KeyPage>(menus_symbol("kf4_menus_key_page"));
    }
    return key_page != nullptr ? key_page(sdl_event) : -1;
}

int journal_menus_open_page(int page) {
    using OpenPage = int (*)(int);
    static OpenPage open_page;
    if (open_page == nullptr) {
        open_page = reinterpret_cast<OpenPage>(menus_symbol("kf4_menus_open_page"));
    }
    return open_page != nullptr ? open_page(page) : 0;
}

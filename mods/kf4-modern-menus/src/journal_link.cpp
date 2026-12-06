// The main menu's Journal: the journal mod's page (kf4-journal), opened through the one function its plugin exports
// for it, kf4_journal_open: the page opens as the journal's own key opens it, and its Back calls `back`, here the
// main menu again. 0 when the journal mod is not loaded, or its page could not open.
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

extern "C" int equipment_open_journal(void (*back)(void)) {
    using Open = int (*)(void (*)(void));
    static Open open;
    if (open == nullptr) {
#ifdef _WIN32
        if (HMODULE journal = GetModuleHandleA("journal.dll")) {
            open = reinterpret_cast<Open>(reinterpret_cast<void *>(GetProcAddress(journal, "kf4_journal_open")));
        }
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
        if (void *journal = path.empty() ? nullptr : dlopen(path.c_str(), RTLD_NOW | RTLD_NOLOAD)) {
            open = reinterpret_cast<Open>(dlsym(journal, "kf4_journal_open"));
        }
#endif
    }
    return open != nullptr ? open(back) : 0;
}

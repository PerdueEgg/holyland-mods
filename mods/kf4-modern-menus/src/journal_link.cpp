// The main menu's Journal: the journal mod's page (kf4-journal), opened through the one function its plugin exports
// for it, kf4_journal_open: the page opens as the journal's own key opens it, and its Back calls `back`, here the
// main menu again. 0 when the journal mod is not loaded, or its page could not open.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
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
        if (void *journal = dlopen("journal.so", RTLD_NOW | RTLD_NOLOAD)) {
            open = reinterpret_cast<Open>(dlsym(journal, "kf4_journal_open"));
        }
#endif
    }
    return open != nullptr ? open(back) : 0;
}

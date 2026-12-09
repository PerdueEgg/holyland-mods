# The journal mod's plugin (built with Holyland: modding/holyland_mod.cmake)
holyland_add_mod(OUTPUT journal GAME RMLUI SDL
    SOURCES plugin.cpp journal.c journal_model.c journal_text.c journal_ui.cpp hooks.c menus_link.cpp)

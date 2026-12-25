# keypad: debounce and scan logic for the 4x4 key matrix. Pure logic: the
# platform layer owns the GPIOs and the 1 ms timer (see sb_keypad.h).
idf_component_register(SRCS "src/sb_keypad.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)

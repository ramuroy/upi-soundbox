# Two keys held together from power-up. No ESP-IDF dependencies.
idf_component_register(SRCS "src/sb_chord.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)

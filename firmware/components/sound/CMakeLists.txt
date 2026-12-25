# sound: turns an announcement (tones, recorded clips, gaps) into samples,
# with the volume applied. Pure logic: I2S belongs to platform/sb_speaker.
idf_component_register(SRCS "src/sb_sound.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)

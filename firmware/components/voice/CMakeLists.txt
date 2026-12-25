# voice: an amount in paise to the ordered list of recorded clips to play
# (English and Hindi), the clip table, and the voice-pack reader/validator.
# Pure logic: playing the clips over I2S is the platform layer's job.
#
# src/sb_voice_clips.c and include/sb_voice_clips.h are generated from
# data/clips.tsv by firmware/tools/voicepack.py gen-c, and committed.
idf_component_register(SRCS "src/sb_voice.c"
                            "src/sb_voice_clips.c"
                            "src/sb_voicepack.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)

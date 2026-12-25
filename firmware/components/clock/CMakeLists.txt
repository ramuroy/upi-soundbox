# clock: which time to believe before the backend has given one. Pure logic:
# reading and setting the clock is main/wall_clock.c, the certificates come
# from platform/sb_trust.
idf_component_register(SRCS "src/sb_clock.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)

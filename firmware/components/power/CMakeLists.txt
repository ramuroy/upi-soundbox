# power: classifies the USB-C source from the two CC pin voltages and maps
# the class to the weak-source limits of decision UP-008. Pure logic: the
# platform layer owns the ADC and the sampling timer (see sb_power.h).
idf_component_register(SRCS "src/sb_power.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)

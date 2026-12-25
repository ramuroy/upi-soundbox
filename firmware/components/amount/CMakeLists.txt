# amount: key presses to an amount in whole paise, and amount formatting.
idf_component_register(SRCS "src/sb_amount.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common)

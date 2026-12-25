# sale: the device sale state machine (docs/architecture.md section 6.3,
# docs/protocol.md section 5.3). Uses the amount component for the entry line,
# the link component's message types and the voice component's clip lists.
# It calls neither the display nor the speaker: it reports what to show and
# what to announce.
idf_component_register(SRCS "src/sb_sale.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common amount link voice)

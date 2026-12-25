# The sale QR code: encodes the upi:// string (through the vendored qrcodegen
# component), works out its place on the 240 x 320 panel and draws it strip
# by strip. Pure logic; tested on a PC in firmware/host_tests.
#
# sb_qr.h does not include qrcodegen.h, so the encoder is a private
# requirement. "common" holds the project-wide types.
idf_component_register(SRCS "src/sb_qr.c"
                       INCLUDE_DIRS "include"
                       REQUIRES common
                       PRIV_REQUIRES qrcodegen)

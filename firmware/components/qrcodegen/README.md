# qrcodegen (vendored)

Project Nayuki's "QR Code generator library", the C port. Third-party code, MIT licence.
It is the QR encoder behind the `qrlayout` component (`sb_qr.h`). Nothing else calls it.

| | |
|---|---|
| Upstream repository | https://github.com/nayuki/QR-Code-generator |
| Project page | https://www.nayuki.io/page/qr-code-generator-library |
| Commit | `9a217d443937f60cc56c1458c39a211d7f2d3af5` |
| Commit date | 2026-11-03T00:09:09Z ("Fixed a word in documentation comments across all language ports.") |
| Fetched | 2026-12-25, `git clone --depth 1` of the repository above |
| Licence | MIT, see `LICENSE.txt` |

## Files

Both source files are copied byte for byte. **They are not modified.**

| File here | Upstream path | SHA-256 |
|---|---|---|
| `src/qrcodegen.c` | `c/qrcodegen.c` | `6a2b9cc65176f2345dde260c74b6d352627e8a0a6385d086ae0e9c5d0913c70c` |
| `include/qrcodegen.h` | `c/qrcodegen.h` | `9eb73b8ba0037c86a25979385fd6d21fbfbb89e56853d05ccdcb2d2bb8e00da3` |
| `LICENSE.txt` | the "License" section of `Readme.markdown` (line 69 to the end of the file), copied unchanged | `5ff8b0a5725eb4dc0b8312247a39513518dfd918ce27b1282bf1bb492ce30d38` |

Written for this project, not from upstream: `CMakeLists.txt` and this `README.md`.

Not taken: the demo and test programs (`qrcodegen-demo.c`, `qrcodegen-test.c`), upstream's
`Makefile`, and the ports to other languages.

## About the licence file

Upstream has no separate licence file. The MIT text is in two places: the "License" section of
`Readme.markdown`, and the comment at the top of each source file. `LICENSE.txt` is the readme
section, unchanged (the SHA-256 of upstream's whole `Readme.markdown` at this commit is
`eea862d8e975c6df197b050e5bd6c93b70c046952ac704b4ee1d213f2393f52a`). The two vendored source
files keep their own copy of the notice in their headers.

## What the library needs

- C99 or newer. Standard headers only: `<assert.h>`, `<limits.h>`, `<stdlib.h>` (for `abs` and
  `labs`), `<string.h>`, `<stdbool.h>`, `<stddef.h>`, `<stdint.h>`.
- No dynamic allocation, no recursion, no floating point, no I/O. The caller supplies both
  buffers.
- It checks its arguments with `assert()`. `sb_qr.c` only calls it with a version from 1 to 13
  and a payload that is known to fit, and only reads a code it has validated first, so those
  assertions cannot fire through `sb_qr`.

## How it is built

- In ESP-IDF: as an ordinary component (`idf_component_register` in `CMakeLists.txt`).
- In the host tests: `firmware/host_tests/Makefile` compiles this folder with
  `-std=c11 -Wall -Wextra`, without the `-Wconversion -Wshadow -Werror` used for the project's
  own code, because the file is not ours to edit.

## How to update

1. Clone upstream and pick a commit.
2. Copy `c/qrcodegen.c` to `src/` and `c/qrcodegen.h` to `include/`, unchanged.
3. Copy the readme's "License" section to `LICENSE.txt` again if it changed.
4. Update the commit, date and the three SHA-256 values in this file
   (`sha256sum src/qrcodegen.c include/qrcodegen.h LICENSE.txt`).
5. Run `make test` in `firmware/host_tests`. `test_qr` checks the capacity table in `sb_qr.c`
   against the library, and the Python test decodes rendered codes with an independent decoder.

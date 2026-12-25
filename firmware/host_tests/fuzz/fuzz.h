/*
 * fuzz.h - a small deterministic mutation fuzzer for the host tests.
 *
 * gcc only: no libFuzzer, no AFL. The components are compiled with
 * -fsanitize=address,undefined and -fsanitize-coverage=trace-pc; fuzz.c
 * counts the edges that a case takes and keeps every input that takes a new
 * one, so later cases start from inputs that already get far.
 *
 * Everything is a string of bytes. A byte target hands them to a parser. A
 * state-machine target reads them as a list of events (fz_u8 and friends), so
 * the same engine invents, cuts, repeats and mixes sequences of events.
 *
 * The cases of a run depend only on the seed, the target and the code: case N
 * of seed S is always the same input. On any failure (a broken invariant, a
 * sanitizer report, a hang) the program prints the seed, the case number and
 * the input in hexadecimal, writes the input to a file, and stops. The input
 * alone is enough to replay it: fuzz -t <target> -x <hex> -v
 */
#ifndef FUZZ_H
#define FUZZ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- random numbers -------------------------------------------------- */

typedef struct {
    uint64_t s;
} fz_rng_t;

void fz_rng_seed(fz_rng_t *r, uint64_t seed);
uint64_t fz_rnd64(fz_rng_t *r);
uint32_t fz_rnd(fz_rng_t *r, uint32_t n); /* 0 .. n-1; 0 for n = 0 */
/* A number that sits on or next to a limit somewhere in the protocol, a power
 * of two or a power of ten. */
uint64_t fz_edge(fz_rng_t *r);

/* ---- mutation -------------------------------------------------------- */

typedef enum {
    FZ_BYTES = 0, /* bits, bytes, little and big endian numbers, pieces */
    FZ_JSON       /* also: members, values, nesting, escapes, bad UTF-8 */
} fz_kind_t;

/* Change buf[0..len) in one to five ways. Returns the new length <= cap. */
size_t fz_mutate(fz_rng_t *r, uint8_t *buf, size_t len, size_t cap, fz_kind_t kind);

/* ---- reading events out of an input ---------------------------------- */

typedef struct {
    const uint8_t *p;
    size_t n;
    size_t at;
} fz_in_t;

bool fz_end(const fz_in_t *in);
uint8_t fz_u8(fz_in_t *in); /* 0 after the end, like the others */
uint16_t fz_u16(fz_in_t *in);
uint32_t fz_u32(fz_in_t *in);
uint64_t fz_u64(fz_in_t *in);
uint32_t fz_below(fz_in_t *in, uint32_t n); /* 0 .. n-1 */
bool fz_chance(fz_in_t *in, uint32_t percent);
/* Copies up to n bytes; returns how many there were. */
size_t fz_take(fz_in_t *in, void *out, size_t n);
/* A generator whose numbers follow from the next bytes of the input. */
fz_rng_t fz_fork(fz_in_t *in);

/* ---- failing --------------------------------------------------------- */

/* Reports the case and ends the program. */
_Noreturn void fz_fail(const char *file, int line, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

#define FZ_CHECK(cond, ...)                          \
    do {                                             \
        if (!(cond)) {                               \
            fz_fail(__FILE__, __LINE__, __VA_ARGS__); \
        }                                            \
    } while (0)

/*
 * True when the run was started with "-k id": a fault that is known already.
 * A check that fails only because of it is then passed over, so that the
 * fuzzer can look for what lies behind. Without -k every check counts.
 */
bool fz_known(const char *id);

/* A line of the story of a case. Printed only with -v (replay). */
void fz_say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* An exact copy on the heap, so that AddressSanitizer sees a read of even one
 * byte past the end. Free it with free(). */
uint8_t *fz_exact(const void *data, size_t len);

/* The length of a string that may have no end: cap when there is none. */
size_t fz_strnlen(const char *s, size_t cap);

/* ---- targets --------------------------------------------------------- */

typedef struct {
    const char *name;
    const char *about;
    fz_kind_t kind;
    size_t max_len;                              /* longest input */
    void (*seeds)(void);                         /* calls fz_seed; may be NULL */
    void (*run)(const uint8_t *data, size_t len); /* one case, from a clean state */
} fz_target_t;

/* Add an input to the corpus of the target being started. */
void fz_seed(const void *data, size_t len);
void fz_seed_text(const char *text);

/* One table per source file, each ending with a NULL name. */
extern const fz_target_t fz_text_targets[];
extern const fz_target_t fz_flash_targets[];
extern const fz_target_t fz_link_targets[];
extern const fz_target_t fz_logic_targets[];
extern const fz_target_t fz_output_targets[];

#endif /* FUZZ_H */

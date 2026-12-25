/*
 * sb_voicepack.h - the voice-pack file format, version 1, and its reader.
 *
 * A voice pack is one block of bytes holding every clip as raw PCM. On the
 * device it is a flash partition (audio_a or audio_b) mapped into memory;
 * the reader works in place on that const buffer, copies nothing and
 * allocates nothing. Packs are built and checked on a PC by
 * firmware/tools/voicepack.py, which implements the same layout.
 *
 * Layout. All integers are little-endian. There are no gaps: each part
 * starts where the one before ends.
 *
 *   offset  size  field
 *   ------  ----  -----------------------------------------------------
 *   HEADER, 64 bytes (SB_VOICEPACK_HEADER_SIZE)
 *        0     4  magic: the ASCII letters "SBVP"
 *        4     2  format version: 1
 *        6     2  header size: 64
 *        8     4  total size of the pack in bytes, hash included
 *       12     4  sample rate in Hz: 16000
 *       16     1  bits per sample: 16
 *       17     1  channels: 1
 *       18     2  flags. bit 0: placeholder voice (machine-made, for
 *                 development). All other bits must be 0.
 *       20     4  pack version: a number the pack's maker chooses
 *       24     4  clip count N: 1 .. SB_VOICEPACK_MAX_CLIPS
 *       28     4  metadata length M in bytes: 0 .. SB_VOICEPACK_MAX_META
 *       32     4  data length D in bytes: even, not 0
 *       36    28  reserved: must be 0
 *   INDEX, N entries of 12 bytes (SB_VOICEPACK_INDEX_ENTRY_SIZE), at 64
 *       +0     4  clip ID: 1 .. 65535, strictly ascending from entry to entry
 *       +4     4  offset of the clip from the start of the data area
 *       +8     4  length of the clip in bytes: even, not 0
 *                 The first clip is at offset 0 and each clip starts where
 *                 the one before ends, so clips cannot overlap, cannot leave
 *                 unused bytes, and together cover the data area exactly.
 *   METADATA, M bytes, then 0 to 3 zero bytes up to a multiple of 4
 *                 UTF-8 text, lines of "key=value" each ending in a line
 *                 feed. No other control characters. Keys in use: label,
 *                 voice, licence, placeholder, tool.
 *   DATA, D bytes: the clips' samples, signed 16-bit little-endian, mono
 *   HASH, 32 bytes: SHA-256 of every byte before it (header, index,
 *                 metadata with its padding, and data)
 *
 * So: total size = 64 + 12 * N + roundup4(M) + D + 32.
 * The data area starts at a multiple of 4 bytes from the start of the pack,
 * so if the pack itself starts at an aligned address the samples can be
 * read as int16_t in place.
 *
 * What the hash is for: it finds a damaged or half-written pack. It does
 * not prove who made the pack, since anyone can compute it. Whether an
 * update comes from the project is the update component's business.
 *
 * The buffer handed to sb_voicepack_open() may be longer than the pack (a
 * whole partition): the pack is its first "total size" bytes.
 */
#ifndef SB_VOICEPACK_H
#define SB_VOICEPACK_H

#include "sb_voice.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SB_VOICEPACK_FORMAT_VERSION 1u
#define SB_VOICEPACK_HEADER_SIZE 64u
#define SB_VOICEPACK_INDEX_ENTRY_SIZE 12u
#define SB_VOICEPACK_HASH_SIZE 32u
#define SB_VOICEPACK_SAMPLE_RATE 16000u
#define SB_VOICEPACK_BITS 16u
#define SB_VOICEPACK_CHANNELS 1u
#define SB_VOICEPACK_MAX_CLIPS 4096u
#define SB_VOICEPACK_MAX_META 4096u
#define SB_VOICEPACK_FLAG_PLACEHOLDER 0x0001u

/* The smallest pack there can be: one clip of one sample, no metadata. */
#define SB_VOICEPACK_MIN_SIZE \
    (SB_VOICEPACK_HEADER_SIZE + SB_VOICEPACK_INDEX_ENTRY_SIZE + 2u + SB_VOICEPACK_HASH_SIZE)

/*
 * SHA-256 of data[0..len), supplied by the platform (mbedTLS on the device,
 * the test implementation on a PC). Returns false if it could not be
 * computed; the pack is then refused.
 */
typedef bool (*sb_sha256_fn)(void *ctx, const uint8_t *data, size_t len, uint8_t out[32]);

typedef enum {
    SB_VOICEPACK_OK = 0,
    SB_VOICEPACK_ERR_ARG,       /* NULL pointer */
    SB_VOICEPACK_ERR_TOO_SHORT, /* the buffer cannot hold even a header */
    SB_VOICEPACK_ERR_MAGIC,     /* not a voice pack (an erased partition, say) */
    SB_VOICEPACK_ERR_VERSION,   /* a format version this code does not read */
    SB_VOICEPACK_ERR_HEADER,    /* a header field breaks a rule */
    SB_VOICEPACK_ERR_AUDIO,     /* not 16 kHz, 16-bit, mono */
    SB_VOICEPACK_ERR_SIZE,      /* sizes do not add up, or pass the buffer */
    SB_VOICEPACK_ERR_INDEX,     /* an index entry breaks a rule */
    SB_VOICEPACK_ERR_META,      /* metadata is not clean UTF-8 text */
    SB_VOICEPACK_ERR_HASH       /* SHA-256 does not match: damaged */
} sb_voicepack_status_t;

/* An opened pack. Every pointer points into the caller's buffer. */
typedef struct {
    const uint8_t *base;   /* start of the pack; NULL when not open */
    const uint8_t *index;  /* clip_count entries of 12 bytes */
    const uint8_t *meta;   /* meta_length bytes of UTF-8, not NUL-terminated */
    const uint8_t *data;   /* data_length bytes of PCM */
    const uint8_t *sha256; /* the 32 hash bytes */
    uint32_t total_size;
    uint32_t clip_count;
    uint32_t meta_length;
    uint32_t data_length;
    uint32_t pack_version;
    uint16_t flags;
} sb_voicepack_t;

/*
 * Check a pack completely and open it. Nothing of the pack is trusted
 * before every rule above has been checked and the hash has matched.
 * On any error *pack is cleared (base == NULL) and the reason is returned.
 */
sb_voicepack_status_t sb_voicepack_open(sb_voicepack_t *pack, const uint8_t *buf, size_t cap,
                                        sb_sha256_fn sha256, void *sha_ctx);

/* True for a pack flagged as a placeholder voice. */
bool sb_voicepack_is_placeholder(const sb_voicepack_t *pack);

/*
 * Find a clip. On success *pcm points at its samples inside the buffer and
 * *bytes is their length (even, not 0), and the function returns true.
 * Otherwise *pcm is NULL, *bytes is 0 and it returns false.
 */
bool sb_voicepack_find(const sb_voicepack_t *pack, sb_clip_id_t id, const uint8_t **pcm,
                       uint32_t *bytes);

/* The i-th clip of the pack, in ID order. For listing a pack. */
bool sb_voicepack_entry(const sb_voicepack_t *pack, uint32_t i, sb_clip_id_t *id,
                        const uint8_t **pcm, uint32_t *bytes);

/* True when every clip of the list is in the pack. An empty list is true. */
bool sb_voicepack_has_all(const sb_voicepack_t *pack, const sb_clip_id_t *ids, size_t n);

/*
 * Which clips does this language need (every row of the clip table for it)
 * that the pack does not have? Returns how many are missing and writes the
 * first cap of their IDs to out, in ID order (out may be NULL when cap is
 * 0). 0 means the language can be spoken in full. A pack that is not open
 * lacks everything. An unknown language returns 0 and writes nothing.
 * When something is missing the device announces with a tone instead.
 */
size_t sb_voicepack_missing(const sb_voicepack_t *pack, sb_lang_t lang, sb_clip_id_t *out,
                            size_t cap);

/*
 * Copy the value of a metadata key (for example "label") as a
 * NUL-terminated string. Returns false, with out[0] = 0, if the key is not
 * there or the value and its NUL do not fit in cap bytes.
 */
bool sb_voicepack_meta_get(const sb_voicepack_t *pack, const char *key, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* SB_VOICEPACK_H */

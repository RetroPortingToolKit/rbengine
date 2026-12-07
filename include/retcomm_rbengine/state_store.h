#ifndef RBE_STATE_STORE_H
#define RBE_STATE_STORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Common, build-specific save files. Engines supply their opaque machine
 * codec, SHA-1 provider and existing atomic persistence provider. No transport
 * or filesystem dependency is added to snapshot-ring users. */
#define RBE_STATE_SLOT_COUNT 10u
#define RBE_STATE_IDENTITY_LIMIT 1024u

typedef struct RbeStateIdentity {
    const char *build;
    const char *content;
    const char *mods;
} RbeStateIdentity;

typedef struct RbeStateHooks {
    void (*digest)(const void *data, size_t size, uint8_t out[20]);
    int (*atomic_store)(const char *utf8_path, const void *data, size_t size);
} RbeStateHooks;

typedef enum RbeStateResult {
    RBE_STATE_OK = 0,
    RBE_STATE_ARGUMENT,
    RBE_STATE_MEMORY,
    RBE_STATE_SIZE,
    RBE_STATE_FORMAT,
    RBE_STATE_BUILD,
    RBE_STATE_CONTENT,
    RBE_STATE_MODS,
    RBE_STATE_CHECKSUM,
    RBE_STATE_READ,
    RBE_STATE_WRITE
} RbeStateResult;

const char *rbe_state_result_message(RbeStateResult result);

/* On success pack/read allocate with malloc; the caller frees the result.
 * Unpack returns a borrowed view into blob, after complete validation.
 * max_bytes bounds the entire file, including its common envelope. */
RbeStateResult rbe_state_pack(const RbeStateIdentity *identity,
    const RbeStateHooks *hooks, const void *payload, size_t payload_size,
    size_t max_bytes, uint8_t **blob, size_t *blob_size);
RbeStateResult rbe_state_unpack(const RbeStateIdentity *identity,
    const RbeStateHooks *hooks, const void *blob, size_t blob_size,
    size_t max_bytes, const uint8_t **payload, size_t *payload_size);

/* The caller owns its save-root selection and creates that directory using
 * its platform filesystem API. Slot numbering, names and file reads/writes
 * live here, shared by all engines. Paths are UTF-8 on every platform. */
RbeStateResult rbe_state_slot_path(const char *directory, unsigned slot,
    char *out, size_t capacity);
int rbe_state_slot_exists(const char *directory, unsigned slot);
RbeStateResult rbe_state_read_slot(const char *directory, unsigned slot,
    size_t max_bytes, uint8_t **blob, size_t *blob_size);
RbeStateResult rbe_state_write_slot(const char *directory, unsigned slot,
    const RbeStateHooks *hooks, const void *blob, size_t blob_size);

#ifdef __cplusplus
}
#endif
#endif

#include "retcomm_rbengine/state_store.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

/* Explicit little-endian fields; never persist compiler structs/pointers.
 * v1 has no legacy loader. Machine-codec changes belong in build identity. */
enum { HEADER_SIZE = 52, FORMAT_VERSION = 1 };
static const uint8_t state_magic[8] = {'R', 'B', 'E', 'S', 'T', 'A', 'T', 'E'};

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static void put32(uint8_t *p, uint32_t v) {
    unsigned i;
    for (i = 0; i < 4; ++i) p[i] = (uint8_t)(v >> (8 * i));
}
static uint64_t get64(const uint8_t *p) {
    return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32;
}
static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}
static int identities(const RbeStateIdentity *id, size_t sizes[3]) {
    const char *strings[3];
    unsigned i;
    if (!id || !id->build || !id->content || !id->mods) return 0;
    strings[0] = id->build; strings[1] = id->content; strings[2] = id->mods;
    for (i = 0; i < 3; ++i) {
        size_t n = 0;
        while (n <= RBE_STATE_IDENTITY_LIMIT && strings[i][n]) ++n;
        if (n > RBE_STATE_IDENTITY_LIMIT || (i != 2 && n == 0)) return 0;
        sizes[i] = n;
    }
    return 1;
}

const char *rbe_state_result_message(RbeStateResult result) {
    switch (result) {
    case RBE_STATE_OK: return "State operation completed";
    case RBE_STATE_ARGUMENT: return "Invalid state storage or slot";
    case RBE_STATE_MEMORY: return "Cannot allocate this state";
    case RBE_STATE_SIZE: return "This state has an invalid size";
    case RBE_STATE_FORMAT: return "This file uses another state format";
    case RBE_STATE_BUILD: return "This state belongs to another build";
    case RBE_STATE_CONTENT: return "This state belongs to another game image";
    case RBE_STATE_MODS: return "This state uses different gameplay mods";
    case RBE_STATE_CHECKSUM: return "This state is damaged";
    case RBE_STATE_READ: return "No readable state in this slot";
    case RBE_STATE_WRITE: return "Cannot save this state; the previous file was preserved";
    }
    return "State operation failed";
}

RbeStateResult rbe_state_pack(const RbeStateIdentity *identity,
    const RbeStateHooks *hooks, const void *payload, size_t payload_size,
    size_t max_bytes, uint8_t **blob, size_t *blob_size) {
    size_t sizes[3], prefix, total, offset;
    const char *strings[3];
    uint8_t *out;
    unsigned i;
    if (blob) *blob = NULL;
    if (blob_size) *blob_size = 0;
    if (!blob || !blob_size || !hooks || !hooks->digest || !payload ||
        !identities(identity, sizes)) return RBE_STATE_ARGUMENT;
    prefix = HEADER_SIZE + sizes[0] + sizes[1] + sizes[2];
    if (!payload_size || prefix > max_bytes || payload_size > max_bytes - prefix)
        return RBE_STATE_SIZE;
    total = prefix + payload_size;
    out = (uint8_t *)malloc(total);
    if (!out) return RBE_STATE_MEMORY;
    memcpy(out, state_magic, 8);
    put32(out + 8, FORMAT_VERSION);
    for (i = 0; i < 3; ++i) put32(out + 12 + i * 4, (uint32_t)sizes[i]);
    put64(out + 24, (uint64_t)payload_size);
    hooks->digest(payload, payload_size, out + 32);
    strings[0] = identity->build; strings[1] = identity->content;
    strings[2] = identity->mods;
    offset = HEADER_SIZE;
    for (i = 0; i < 3; ++i) {
        memcpy(out + offset, strings[i], sizes[i]);
        offset += sizes[i];
    }
    memcpy(out + prefix, payload, payload_size);
    *blob = out; *blob_size = total;
    return RBE_STATE_OK;
}

RbeStateResult rbe_state_unpack(const RbeStateIdentity *identity,
    const RbeStateHooks *hooks, const void *blob, size_t blob_size,
    size_t max_bytes, const uint8_t **payload, size_t *payload_size) {
    const uint8_t *data = (const uint8_t *)blob;
    const char *strings[3];
    const RbeStateResult mismatch[3] = {RBE_STATE_BUILD, RBE_STATE_CONTENT, RBE_STATE_MODS};
    size_t expected[3], sizes[3], prefix = HEADER_SIZE, offset;
    uint64_t length;
    uint8_t checksum[20];
    unsigned i;
    if (payload) *payload = NULL;
    if (payload_size) *payload_size = 0;
    if (!payload || !payload_size || !data || !hooks || !hooks->digest ||
        !identities(identity, expected)) return RBE_STATE_ARGUMENT;
    if (blob_size < HEADER_SIZE || blob_size > max_bytes) return RBE_STATE_SIZE;
    if (memcmp(data, state_magic, 8) || get32(data + 8) != FORMAT_VERSION)
        return RBE_STATE_FORMAT;
    for (i = 0; i < 3; ++i) {
        sizes[i] = get32(data + 12 + i * 4);
        if (sizes[i] > RBE_STATE_IDENTITY_LIMIT || (i != 2 && sizes[i] == 0))
            return RBE_STATE_FORMAT;
        prefix += sizes[i];
    }
    length = get64(data + 24);
    if (prefix > blob_size || !length || length != (uint64_t)(blob_size - prefix))
        return RBE_STATE_SIZE;
    strings[0] = identity->build; strings[1] = identity->content;
    strings[2] = identity->mods;
    offset = HEADER_SIZE;
    for (i = 0; i < 3; ++i) {
        if (sizes[i] != expected[i] || memcmp(data + offset, strings[i], sizes[i]))
            return mismatch[i];
        offset += sizes[i];
    }
    hooks->digest(data + prefix, (size_t)length, checksum);
    if (memcmp(checksum, data + 32, sizeof(checksum))) return RBE_STATE_CHECKSUM;
    *payload = data + prefix; *payload_size = (size_t)length;
    return RBE_STATE_OK;
}

RbeStateResult rbe_state_slot_path(const char *directory, unsigned slot,
    char *out, size_t capacity) {
    size_t length;
    int written;
    if (!directory || !*directory || slot >= RBE_STATE_SLOT_COUNT || !out || !capacity)
        return RBE_STATE_ARGUMENT;
    length = strlen(directory);
    written = snprintf(out, capacity, "%s%sstate-slot-%02u.rbst", directory,
        directory[length - 1] == '/' || directory[length - 1] == '\\' ? "" : "/", slot + 1);
    if (written < 0 || (size_t)written >= capacity) {
        out[0] = 0;
        return RBE_STATE_ARGUMENT;
    }
    return RBE_STATE_OK;
}

static char *slot_path(const char *directory, unsigned slot) {
    size_t length;
    char *path;
    if (!directory) return NULL;
    length = strlen(directory);
    if (!length || length > 65536) return NULL;
    path = (char *)malloc(length + 48);
    if (!path) return NULL;
    if (rbe_state_slot_path(directory, slot, path, length + 48) != RBE_STATE_OK) {
        free(path); return NULL;
    }
    return path;
}

static FILE *open_read(const char *path) {
#ifdef _WIN32
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0);
    wchar_t *wide;
    FILE *file;
    if (length <= 0) return NULL;
    wide = (wchar_t *)malloc((size_t)length * sizeof(wchar_t));
    if (!wide) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, length)) {
        free(wide); return NULL;
    }
    file = _wfopen(wide, L"rb");
    free(wide);
    return file;
#else
    return fopen(path, "rb");
#endif
}

int rbe_state_slot_exists(const char *directory, unsigned slot) {
    char *path = slot_path(directory, slot);
    FILE *file;
    if (!path) return 0;
    file = open_read(path);
    free(path);
    if (!file) return 0;
    fclose(file);
    return 1;
}

RbeStateResult rbe_state_read_slot(const char *directory, unsigned slot,
    size_t max_bytes, uint8_t **blob, size_t *blob_size) {
    char *path;
    FILE *file;
    long length;
    uint8_t *data;
    int complete;
    if (blob) *blob = NULL;
    if (blob_size) *blob_size = 0;
    if (!blob || !blob_size || slot >= RBE_STATE_SLOT_COUNT) return RBE_STATE_ARGUMENT;
    path = slot_path(directory, slot);
    if (!path) return RBE_STATE_ARGUMENT;
    file = open_read(path);
    free(path);
    if (!file) return RBE_STATE_READ;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) <= 0 ||
        (uint64_t)length > (uint64_t)max_bytes || fseek(file, 0, SEEK_SET)) {
        fclose(file); return RBE_STATE_SIZE;
    }
    data = (uint8_t *)malloc((size_t)length);
    if (!data) { fclose(file); return RBE_STATE_MEMORY; }
    complete = fread(data, 1, (size_t)length, file) == (size_t)length;
    if (complete) complete = fgetc(file) == EOF && !ferror(file);
    if (fclose(file)) complete = 0;
    if (!complete) { free(data); return RBE_STATE_READ; }
    *blob = data; *blob_size = (size_t)length;
    return RBE_STATE_OK;
}

RbeStateResult rbe_state_write_slot(const char *directory, unsigned slot,
    const RbeStateHooks *hooks, const void *blob, size_t blob_size) {
    char *path;
    int ok;
    if (!hooks || !hooks->atomic_store || !blob || !blob_size || slot >= RBE_STATE_SLOT_COUNT)
        return RBE_STATE_ARGUMENT;
    path = slot_path(directory, slot);
    if (!path) return RBE_STATE_ARGUMENT;
    ok = hooks->atomic_store(path, blob, blob_size);
    free(path);
    return ok ? RBE_STATE_OK : RBE_STATE_WRITE;
}

static int model_read_source(pid_t pid, uint64_t base, uint64_t hero, uint64_t *result, uint64_t *alias) {
    uint64_t context = 0;
    if (rd(pid, hero + 0x5d0, &context, 8)) return -1;
    if (!context) { *alias = 0; return rd(pid, hero + 0x30, result, 8); }
    uint64_t key, buckets, node;
    uint32_t count;
    if (rd(pid, context + 0x38, &key, 8) || rd(pid, base + 0x540c470, &count, 4) ||
        !count || count > 65536 || rd(pid, base + 0x540c478, &buckets, 8)) return -1;
    const uint32_t hash = (uint32_t)key ^ (uint32_t)(key >> 32);
    if (rd(pid, buckets + (uint64_t)(hash % count) * 8, &node, 8)) return -1;
    for (unsigned i = 0; node && i < 128; i++) {
        uint8_t entry[56];
        if (rd(pid, node, entry, sizeof(entry))) return -1;
        uint64_t found; uint32_t stored_hash;
        memcpy(&found, entry, 8); memcpy(&stored_hash, entry + 0x28, 4);
        if (found == key && stored_hash == hash) {
            memcpy(result, entry + 8, 8); *alias = key; return 0;
        }
        memcpy(&node, entry + 0x30, 8);
    }
    return -1;
}
#include "model_preset.h"
static int model_configure(pid_t pid, uint64_t base, struct outfit_control *s, int install) {
    uint64_t hero = 0, mesh = 0, metadata[3], definition, alias, groups, method;
    uint32_t count;
    if (rd(pid, base + OUTFIT_HERO_GLOBAL, &hero, 8) || !hero ||
        rd(pid, hero + 0x480, &mesh, 8) || !mesh || rd(pid, mesh, metadata, sizeof(metadata)) ||
        metadata[0] != hero || (uint32_t)metadata[2] != MODEL_PRESET_NODES ||
        model_read_source(pid, base, hero, &definition, &alias) ||
        rd(pid, definition + 0x90, &groups, 8) || rd(pid, definition + 0x98, &count, 4) ||
        count != MODEL_PRESET_BITS || rd(pid, base + OUTFIT_HERO_VTABLE + 0x220, &method, 8) ||
        method != base + 0x14211b0) {
        puts("Live character/model does not match the verified adult Atsu preset"); return 1;
    }
    const size_t bytes = (size_t)count * 0x68;
    uint8_t *schema = malloc(bytes);
    if (!schema) return 1;
    for (size_t off = 0; off < bytes;) {
        const size_t n = bytes - off > 0x10000 ? 0x10000 : bytes - off;
        if (rd(pid, groups + off, schema + off, n)) { free(schema); return 1; }
        off += n;
    }
    uint64_t fingerprint = UINT64_C(0xcbf29ce484222325);
    for (unsigned i = 0; i < count; i++) {
        uint16_t start, end;
        memcpy(&start, schema + i * 0x68 + 0x16, 2);
        memcpy(&end, schema + i * 0x68 + 0x18, 2);
        if (start != i || end <= i || end > count) { free(schema); return 1; }
        for (unsigned j = 0; j < 8; j++) fingerprint = (fingerprint ^ schema[i * 0x68 + j]) * UINT64_C(0x100000001b3);
    }
    free(schema);
    if (fingerprint != MODEL_PRESET_KEY_HASH) {
        puts("Live model group schema differs; no model preset installed"); return 1;
    }
    uint64_t local = 0, effective = 0;
    uint32_t local_bits = 0, effective_bits = 0;
    if (rd(pid, hero + 0x518, &local_bits, 4) || local_bits != count ||
        rd(pid, hero + 0x520, &local, 8) || rd(pid, hero + 0x530, &effective_bits, 4) ||
        effective_bits != count || rd(pid, hero + 0x538, &effective, 8)) return 1;
    s->model_hero = hero; s->model_mesh = mesh; s->model_info = metadata[1];
    s->model_source = definition; s->model_table = groups; s->model_alias = alias;
    s->model_local = local; s->model_effective = effective;
    s->model_bits = count; s->model_count = 0; s->model_active = 0; s->model_status = 1;
    s->model_native_wait = 0;
    s->model_preset_loaded = 1; s->model_preset_nodes = MODEL_PRESET_NODES;
    memcpy(s->model_preset_flags, model_preset_flags, sizeof(model_preset_flags));
    const size_t offset = offsetof(struct outfit_control, model_hero);
    if (!install) return 0;
    if (wr(pid, OUTFIT_CONTROL_STATE + offset, (const uint8_t *)s + offset, sizeof(*s) - offset)) return 1;
    printf("MODEL PRESET ready: %u groups; schema=%#lx; current outfit will be saved on activation\n",
        count, (unsigned long)fingerprint);
    return 0;
}

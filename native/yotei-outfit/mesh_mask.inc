/* FAILED data-only candidate: the delta persisted but did not change rendering.
 * Apply is disabled. Read-only checking and backup restoration remain available.
 * These fields are model-adjacent; their exact semantics are not yet verified. */
struct mesh_source_header {
    char magic[8]; uint32_t version, pid; uint64_t base, hero, mesh, info;
    uint32_t nodes, bits, bytes, count;
};
struct mesh_source_entry {
    uint32_t offset, reserved; uint64_t pointer; uint8_t normal[160], spa[160];
};
struct mesh_source { struct mesh_source_header header; struct mesh_source_entry entry[2]; };
_Static_assert(sizeof(struct mesh_source_header) == 64, "mesh source header ABI");
_Static_assert(sizeof(struct mesh_source_entry) == 336, "mesh source entry ABI");

static int mesh_file_write(int fd, const void *data, size_t size) {
    size_t off = 0;
    while (off < size) {
        const ssize_t n = write(fd, (const uint8_t *)data + off, size - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        off += (size_t)n;
    }
    return 0;
}
static int mesh_load(const char *path, struct mesh_source *source) {
    FILE *stream = fopen(path, "rb");
    if (!stream) { printf("Cannot open %s\n", path); return -1; }
    const int ok = fread(source, 1, sizeof(*source), stream) == sizeof(*source) && fgetc(stream) == EOF;
    fclose(stream);
    return ok ? 0 : -1;
}
static int mesh_validate(pid_t pid, uint64_t base, const struct mesh_source *source) {
    const struct mesh_source_header *h = &source->header;
    if (memcmp(h->magic, "YOMASK01", 8) || h->version != 1 || h->pid != (uint32_t)pid ||
        h->base != base || h->bits != 1224 || h->bytes != 160 || h->count != 2) return -1;
    uint64_t hero = 0, vtable = 0, mesh = 0, fields[3];
    if (rd(pid, base + OUTFIT_HERO_GLOBAL, &hero, 8) || hero != h->hero ||
        rd(pid, hero, &vtable, 8) || vtable != base + OUTFIT_HERO_VTABLE ||
        rd(pid, hero + 0x480, &mesh, 8) || mesh != h->mesh || rd(pid, mesh, fields, sizeof(fields)) ||
        fields[0] != hero || fields[1] != h->info || (uint32_t)fields[2] != h->nodes) return -1;
    uint32_t nodes = 0;
    if (rd(pid, h->info, &nodes, 4) || nodes != h->nodes) return -1;
    for (unsigned i = 0; i < 2; i++) {
        const struct mesh_source_entry *entry = &source->entry[i];
        if (entry->offset != (i ? 0x530u : 0x518u)) return -1;
        struct { uint32_t bits, unused; uint64_t pointer; uint32_t flags, padding; } desc;
        if (rd(pid, hero + entry->offset, &desc, sizeof(desc)) || desc.bits != h->bits ||
            desc.pointer != entry->pointer || desc.flags != 5) return -1;
        if (entry->pointer < UINT64_C(0x1000000000) || entry->pointer >= UINT64_C(0x1026bff000)) return -1;
        unsigned changed = 0;
        for (unsigned j = 0; j < 160; j++) {
            const uint8_t delta = entry->normal[j] ^ entry->spa[j];
            if (j >= 153 && delta) return -1;
            changed += (unsigned)__builtin_popcount((unsigned)delta);
        }
        if (!changed || changed > 128) return -1;
    }
    return 0;
}
static int mesh_mask_main(pid_t pid, uint64_t base, int operation) {
    if (operation > 0) {
        puts("Mesh-delta application disabled: this candidate did not change the rendered model");
        return 1;
    }
    const char *input = operation < 0 ? "/data/yotei-outfit/mesh-mask-active.bin" : "/data/yotei-outfit/mesh-mask-source.bin";
    const char *active = "/data/yotei-outfit/mesh-mask-active.bin";
    struct mesh_source source;
    if (mesh_load(input, &source) || mesh_validate(pid, base, &source)) {
        puts("Mesh experiment refused: source/session/model/bitfield identity differs"); return 1;
    }
    if (operation > 0 && !access(active, F_OK)) {
        puts("A mesh-mask backup is already active; restore it first"); return 1;
    }
    struct mesh_source backup = source;
    uint8_t before[2][160], after[2][160];
    unsigned changed = 0, mismatches = 0;
    for (unsigned i = 0; i < 2; i++) {
        const struct mesh_source_entry *entry = &source.entry[i];
        if (rd(pid, entry->pointer, before[i], 160)) return 1;
        unsigned bits = 0;
        for (unsigned j = 0; j < 160; j++) {
            const uint8_t delta = entry->normal[j] ^ entry->spa[j];
            if (operation >= 0 && (before[i][j] & delta) != (entry->normal[j] & delta)) mismatches++;
            const uint8_t wanted = operation < 0 ? entry->normal[j] : entry->spa[j];
            after[i][j] = (before[i][j] & (uint8_t)~delta) | (wanted & delta);
            bits += (unsigned)__builtin_popcount((unsigned)delta);
        }
        changed += bits;
        printf("MESH BITFIELD actor+%#x pointer=%#lx affected_bits=%u\n",
            entry->offset, (unsigned long)entry->pointer, bits);
        memcpy(backup.entry[i].normal, before[i], 160);
        memcpy(backup.entry[i].spa, after[i], 160);
    }
    if (operation >= 0 && mismatches) {
        printf("Mesh delta refused: %u affected source bytes differ from the outside-spa baseline; no writes\n", mismatches);
        return 1;
    }
    if (!operation) {
        printf("MESH CHECK passed: same model, %u changed bits, outside baseline matches; no writes\n", changed);
        return 0;
    }
    if (operation > 0) {
        const int fd = open(active, O_WRONLY | O_CREAT | O_EXCL, 0666);
        if (fd < 0) return 1;
        const int failed = mesh_file_write(fd, &backup, sizeof(backup));
        close(fd);
        if (failed) { unlink(active); return 1; }
    }
    for (unsigned i = 0; i < 2; i++) {
        uint8_t verify[160];
        if (wr(pid, source.entry[i].pointer, after[i], 160) ||
            rd(pid, source.entry[i].pointer, verify, 160) || memcmp(after[i], verify, 160)) {
            int restored = 1;
            for (unsigned k = 0; k < 2; k++) if (wr(pid, source.entry[k].pointer, before[k], 160)) restored = 0;
            if (operation > 0 && restored) unlink(active);
            puts("Mesh write/readback failed; prior bytes restoration attempted"); return 1;
        }
    }
    if (operation < 0) {
        if (unlink(active)) return 1;
        puts("MESH DELTA RESTORED: only recorded delta bits restored; unrelated current bits preserved");
    } else puts("MESH DELTA APPLIED: backup retained; inspect screenshot before claiming a visual result");
    return 0;
}

#ifndef YOTEI_MESH_PRIVATE_PACKET_H
#define YOTEI_MESH_PRIVATE_PACKET_H
#include "garment_upload.h"
#define MESH_PRIVATE_BYTES 3072u
#define MESH_PRIVATE_OFFSET UINT64_C(0x700000)
#if defined(OUTFIT_SLOT_COMBO) && OUTFIT_SLOT_COMBO
#ifdef SLOT_PACKET_HASH
#define MESH_PRIVATE_HASH ((uint64_t)(SLOT_PACKET_HASH)) /* per-outfit packet (build define) */
#else
#define MESH_PRIVATE_HASH UINT64_C(0xb23e826588f5e992) /* red top + Chic skirt, 8cm physics margin (native-private-mesh-combo.bin) */
#endif
#else
#define MESH_PRIVATE_HASH UINT64_C(0xc47fccfa24c44e32) /* wide-header packet (straps reach neck); original 0x53b32489f72c6d8e */
#endif
#define MESH_PRIVATE_UNRESIDENT UINT64_C(0x400000000000)
/* Index count of the imported garment: 8793 for the halter top alone, larger
 * for the combined top+skirt packet; any whole-triangle u16 mesh is accepted. */
static inline int mesh_private_indices_ok(uint32_t count) { return count && !(count%3) && count<=3u*65535u; }
static inline uint64_t mesh_private_q(const uint8_t *p,size_t o) { uint64_t v;memcpy(&v,p+o,8);return v; }
static inline void mesh_private_pointer(uint8_t *p,size_t o,uint64_t v) { memcpy(p+o,&v,8); }
/* Optional second block (direct memory owned by the control hook): stream and
 * index offsets tagged with MESH_PRIVATE_EXTRA_TAG are relative to it, so large
 * outfits are not limited by the 8 MiB pool. Untagged offsets stay pool-relative. */
#define MESH_PRIVATE_EXTRA_TAG UINT64_C(0x40000000)
static uint64_t mesh_private_extra_base,mesh_private_extra_bytes;
static inline int mesh_private_stream_ok(uint64_t off) {
    if (off<GARMENT_UPLOAD_BYTES) return 1;
    return off>=MESH_PRIVATE_EXTRA_TAG && mesh_private_extra_base && off-MESH_PRIVATE_EXTRA_TAG<mesh_private_extra_bytes;
}
static inline uint64_t mesh_private_stream_address(uint64_t base,uint64_t off) {
    return off>=MESH_PRIVATE_EXTRA_TAG ? mesh_private_extra_base+(off-MESH_PRIVATE_EXTRA_TAG) : base+off;
}
/* Exact prepared fixture, not a general SMesh deserializer. Validate the entire
 * address-free component before relocation; no actor/source bytes are touched. */
static inline int mesh_private_prepare(uint8_t *bytes,size_t size,uint64_t base) {
    if (!bytes || size!=MESH_PRIVATE_BYTES || !base || (base&0x1ffff) ||
        base>UINT64_C(0x1000000000000)-GARMENT_UPLOAD_BYTES ||
        garment_upload_hash(bytes,size)!=MESH_PRIVATE_HASH) return 1;
    for (unsigned lod=0;lod<6;lod++) {
        const uint8_t *mesh=bytes+lod*512;uint16_t attrs;uint32_t count;
        memcpy(&attrs,mesh+0x70,2);memcpy(&count,mesh+0x74,4);
        if (attrs!=7 || mesh[0x7c]!=7 || (mesh[0x1d]&0x20) || !mesh_private_indices_ok(count) ||
            mesh_private_q(mesh,0x10)!=0x600000 || mesh_private_q(mesh,0x60)!=MESH_PRIVATE_OFFSET+lod*512+0xd0 ||
            mesh_private_q(mesh,0x68)!=MESH_PRIVATE_OFFSET+lod*512+0x180) return 1;
        const unsigned fields[]={0x10,0x60,0x68};
        for (unsigned i=0;i<3;i++) if (mesh_private_q(mesh,fields[i])>=GARMENT_UPLOAD_BYTES) return 1;
        if (!mesh_private_stream_ok(mesh_private_q(mesh,0x58))) return 1;
        for (unsigned i=0;i<7;i++) {
            uint32_t words[4];memcpy(words,mesh+0x180+i*16,sizeof(words));
            const uint64_t target=mesh_private_q(mesh,0xd0+i*24);
            if (!mesh_private_stream_ok(target) || words[0]!=(uint32_t)target || (words[1]&0xffff)) return 1;
        }
    }
    for (unsigned lod=0;lod<6;lod++) {
        uint8_t *mesh=bytes+lod*512;const unsigned fields[]={0x10,0x60,0x68};
        /* Native0x15b3070 clears low24 triangle bits AND bit46, then publishes
         * either resident triangle count or bit46 for missing streams. These
         * streams are privately owned/resident, independent of donor streaming. */
        const uint64_t flags=mesh_private_q(mesh,0x18);uint32_t count;memcpy(&count,mesh+0x74,4);
        mesh_private_pointer(mesh,0x18,(flags&~(MESH_PRIVATE_UNRESIDENT|UINT64_C(0xffffff)))|(count/3));
        for (unsigned i=0;i<3;i++) mesh_private_pointer(mesh,fields[i],base+mesh_private_q(mesh,fields[i]));
        mesh_private_pointer(mesh,0x58,mesh_private_stream_address(base,mesh_private_q(mesh,0x58)));
        for (unsigned i=0;i<7;i++) {
            const uint64_t pointer=mesh_private_stream_address(base,mesh_private_q(mesh,0xd0+i*24));
            uint32_t words[4];memcpy(words,mesh+0x180+i*16,sizeof(words));
            mesh_private_pointer(mesh,0xd0+i*24,pointer);
            words[0]=(uint32_t)pointer;words[1]=(words[1]&0xffff0000)|(uint32_t)(pointer>>32);
            memcpy(mesh+0x180+i*16,words,sizeof(words));
        }
    }
    return 0;
}
/* New generation in unused backing: keep old GPU-visible records unchanged.
 * The borrowed +0x48 header token comes from a fresh supported donor snapshot;
 * its renderer meaning is not inferred here. Stream descriptors stay immutable. */
static inline int mesh_private_shadow_record(uint8_t *mesh,const uint8_t *source,uint64_t base,uint64_t offset,unsigned lod) {
    uint32_t source_triangles=0,source_indices=0,private_indices=0;
    if (source) { memcpy(&source_triangles,source+0x18,4);memcpy(&source_indices,source+0x74,4); }
    if (mesh) memcpy(&private_indices,mesh+0x74,4);
    if (!mesh || !source || !base || (base&0x1ffff) || base>UINT64_C(0x1000000000000)-GARMENT_UPLOAD_BYTES ||
        lod>=6 || offset<0x704000 || (offset&0xfff) || offset>0x7f0000-MESH_PRIVATE_BYTES ||
        (source[0x1d]&0x20) || !source_indices || source_indices%3 ||
        ((source_triangles&0xffffff)!=0 && (source_triangles&0xffffff)!=source_indices/3) || !mesh_private_indices_ok(private_indices) ||
        mesh_private_q(mesh,0x60)!=base+MESH_PRIVATE_OFFSET+(uint64_t)lod*512+0xd0 ||
        mesh_private_q(mesh,0x68)!=base+MESH_PRIVATE_OFFSET+(uint64_t)lod*512+0x180) return 1;
    /* Native CPU draw consumers mask the low24 bits at +0x18 as the triangle
     * count. Borrow current control flags, retain imported triangle count. */
    memcpy(mesh+0x18,source+0x18,8);
    uint64_t imported_flags=mesh_private_q(mesh,0x18);
    imported_flags=(imported_flags&~(MESH_PRIVATE_UNRESIDENT|UINT64_C(0xffffff)))|(private_indices/3);
    mesh_private_pointer(mesh,0x18,imported_flags);
    memcpy(mesh+0x48,source+0x48,8);
    mesh_private_pointer(mesh,0x60,base+offset+(uint64_t)lod*512+0xd0);
    mesh_private_pointer(mesh,0x68,base+offset+(uint64_t)lod*512+0x180);
    mesh_private_pointer(mesh,0x50,UINT64_C(0x594f54454d455348)+((offset-MESH_PRIVATE_OFFSET)>>12)*16+lod);
    return 0;
}
#endif

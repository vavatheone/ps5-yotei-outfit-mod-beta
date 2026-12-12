#ifndef YOTEI_GARMENT_UPLOAD_H
#define YOTEI_GARMENT_UPLOAD_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define GARMENT_UPLOAD_BYTES UINT64_C(0x800000)
#define GARMENT_UPLOAD_MAX_SECTIONS 16u
struct garment_upload_header {
    char magic[8]; uint32_t version,count;
    uint64_t file_bytes,allocation_bytes,table_hash,payload_hash;
};
struct garment_upload_section {
    char name[32]; uint64_t offset,size,hash; uint32_t kind,alignment;
};
_Static_assert(sizeof(struct garment_upload_header)==48,"upload header layout");
_Static_assert(sizeof(struct garment_upload_section)==64,"upload section layout");
static inline uint64_t garment_upload_hash(const void *data,size_t size) {
    const uint8_t *bytes=data; uint64_t hash=UINT64_C(0xcbf29ce484222325);
    for (size_t i=0;i<size;i++) hash=(hash^bytes[i])*UINT64_C(0x100000001b3);
    return hash;
}
/* Address-free image validation only; this does not create render resources. */
static inline int garment_upload_validate(const uint8_t *data,size_t size) {
    if (!data || size<sizeof(struct garment_upload_header)) return 1;
    const struct garment_upload_header *header=(const void *)data;
    if (memcmp(header->magic,"YOGPU01\0",8) || header->version!=1 || !header->count ||
        header->count>GARMENT_UPLOAD_MAX_SECTIONS || header->file_bytes!=size ||
        header->allocation_bytes!=GARMENT_UPLOAD_BYTES || size!=GARMENT_UPLOAD_BYTES) return 1;
    const size_t table_bytes=header->count*sizeof(struct garment_upload_section);
    const size_t start=sizeof(*header)+table_bytes;
    if (start>size || garment_upload_hash(data+sizeof(*header),table_bytes)!=header->table_hash ||
        garment_upload_hash(data+start,size-start)!=header->payload_hash) return 2;
    const struct garment_upload_section *sections=(const void *)(data+sizeof(*header));
    uint64_t end=4096;
    for (unsigned i=0;i<header->count;i++) {
        const struct garment_upload_section *section=&sections[i];
        unsigned name_size=0;
        for (;name_size<32 && section->name[name_size];name_size++) {
            const unsigned char c=(unsigned char)section->name[name_size];
            if (!((c>='a' && c<='z') || (c>='0' && c<='9') || c=='-' || c=='_' || c=='.')) return 3;
        }
        if (!name_size || name_size==32) return 3;
        for (unsigned j=name_size;j<32;j++) if (section->name[j]) return 3;
        for (unsigned j=0;j<i;j++) if (!strcmp(section->name,sections[j].name)) return 3;
        if (section->kind<1 || section->kind>3 || section->alignment!=(section->kind==2?4096u:256u) ||
            section->offset<end || (section->offset&(section->alignment-1)) ||
            section->offset>size || !section->size || section->size>size-section->offset) return 4;
        if (garment_upload_hash(data+(size_t)section->offset,(size_t)section->size)!=section->hash) return 5;
        end=section->offset+section->size;
    }
    return 0;
}
#endif

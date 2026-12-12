#ifndef YOTEI_TEXTURE_DESCRIPTORS_H
#define YOTEI_TEXTURE_DESCRIPTORS_H
#include "garment_upload.h"
struct texture_descriptor_fixup {
    char name[32]; uint64_t descriptor_offset,texture_offset,texture_bytes; uint32_t format,reserved;
};
_Static_assert(sizeof(struct texture_descriptor_fixup)==64,"texture fixup layout");
static inline struct garment_upload_section *texture_section(uint8_t *image,const char *name) {
    const struct garment_upload_header *header=(const void *)image;
    struct garment_upload_section *sections=(void *)(image+sizeof(*header));
    for (unsigned i=0;i<header->count;i++) if (!strcmp(sections[i].name,name)) return &sections[i];
    return NULL;
}
/* Relocate private SRDs inside an already validated upload image. No global
 * registry descriptor is read or written; GPU draw publication is separate. */
static inline int texture_descriptors_relocate(uint8_t *image,size_t size,uint64_t base) {
    if (garment_upload_validate(image,size) || !base || (base&0x1ffff) || base>UINT64_C(0xffffffffffff)-size) return 1;
    struct garment_upload_section *descriptors=texture_section(image,"texture-descriptors");
    struct garment_upload_section *fixup_section=texture_section(image,"texture-fixups");
    if (!descriptors || !fixup_section || descriptors->kind!=3 || fixup_section->kind!=3 ||
        descriptors->size!=5*32 || fixup_section->size!=5*sizeof(struct texture_descriptor_fixup)) return 2;
    const struct texture_descriptor_fixup *fixups=(const void *)(image+(size_t)fixup_section->offset);
    for (unsigned i=0;i<5;i++) {
        const struct texture_descriptor_fixup *fixup=&fixups[i];
        if (!memchr(fixup->name,0,32) || fixup->reserved ||
            fixup->descriptor_offset!=descriptors->offset+i*32) return 3;
        const struct garment_upload_section *texture=texture_section(image,fixup->name);
        if (!texture || texture->kind!=2 || texture->offset!=fixup->texture_offset || texture->size!=fixup->texture_bytes) return 3;
        const uint32_t *words=(const void *)(image+(size_t)fixup->descriptor_offset);
        const uint32_t format=(words[1]>>20)&511;
        const uint32_t width=(((words[2]&4095)<<2)|(words[1]>>30))+1,height=((words[2]>>14)&16383)+1;
        if (words[0] || (words[1]&255) || format!=fixup->format || (format!=169 && format!=175 && format!=177) ||
            width!=1024 || height!=1024 || words[3]>>28!=9 || ((words[3]>>20)&31)!=5 ||
            ((words[3]>>25)&7) || ((words[3]>>12)&15) || ((words[3]>>16)&15)!=10 ||
            (words[4]&UINT32_C(0x1fff1fff)) || (words[6]&(1u<<21)) ||
            texture->size!=(format==177?UINT64_C(1400832):UINT64_C(700416))) return 4;
    }
    /* Validate the complete plan before changing any descriptor bytes. */
    for (unsigned i=0;i<5;i++) {
        const struct texture_descriptor_fixup *fixup=&fixups[i];
        const uint64_t address=base+fixup->texture_offset;
        uint32_t *words=(void *)(image+(size_t)fixup->descriptor_offset);
        words[0]=(uint32_t)(address>>8);words[1]=(words[1]&~255u)|(uint32_t)(address>>40);
    }
    descriptors->hash=garment_upload_hash(image+(size_t)descriptors->offset,(size_t)descriptors->size);
    struct garment_upload_header *header=(void *)image;
    const size_t table=header->count*sizeof(struct garment_upload_section),start=sizeof(*header)+table;
    header->table_hash=garment_upload_hash(image+sizeof(*header),table);
    header->payload_hash=garment_upload_hash(image+start,size-start);
    return garment_upload_validate(image,size)?5:0;
}
#endif

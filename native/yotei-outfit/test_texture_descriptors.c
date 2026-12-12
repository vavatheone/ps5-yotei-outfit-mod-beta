#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "texture_descriptors.h"
static void refresh(uint8_t *image,struct garment_upload_section *changed) {
    changed->hash=garment_upload_hash(image+changed->offset,(size_t)changed->size);
    struct garment_upload_header *header=(void *)image;
    const size_t table=header->count*sizeof(struct garment_upload_section),start=sizeof(*header)+table;
    header->table_hash=garment_upload_hash(image+sizeof(*header),table);
    header->payload_hash=garment_upload_hash(image+start,(size_t)GARMENT_UPLOAD_BYTES-start);
}
int main(int argc,char **argv) {
    assert(argc==2); FILE *file=fopen(argv[1],"rb"); assert(file);
    uint8_t *image=malloc((size_t)GARMENT_UPLOAD_BYTES); assert(image);
    assert(fread(image,1,(size_t)GARMENT_UPLOAD_BYTES,file)==GARMENT_UPLOAD_BYTES && fgetc(file)==EOF); fclose(file);
    assert(!garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES));
    const uint64_t base=UINT64_C(0xb499f20000);
    assert(texture_descriptors_relocate(image,(size_t)GARMENT_UPLOAD_BYTES,base+1)==1);
    assert(texture_descriptors_relocate(image,(size_t)GARMENT_UPLOAD_BYTES,UINT64_C(0x1000000000000))==1);
    struct garment_upload_section *table=texture_section(image,"texture-fixups"); assert(table);
    struct texture_descriptor_fixup *fixups=(void *)(image+table->offset);
    uint32_t original[5][8];
    for (unsigned i=0;i<5;i++) memcpy(original[i],image+fixups[i].descriptor_offset,32);
    fixups[4].descriptor_offset+=32; refresh(image,table);
    uint64_t before=garment_upload_hash(image,(size_t)GARMENT_UPLOAD_BYTES);
    assert(texture_descriptors_relocate(image,(size_t)GARMENT_UPLOAD_BYTES,base)==3);
    assert(garment_upload_hash(image,(size_t)GARMENT_UPLOAD_BYTES)==before);
    fixups[4].descriptor_offset-=32; fixups[4].format=999; refresh(image,table);
    before=garment_upload_hash(image,(size_t)GARMENT_UPLOAD_BYTES);
    assert(texture_descriptors_relocate(image,(size_t)GARMENT_UPLOAD_BYTES,base)==4);
    assert(garment_upload_hash(image,(size_t)GARMENT_UPLOAD_BYTES)==before);
    fixups[4].format=175; refresh(image,table);
    assert(!texture_descriptors_relocate(image,(size_t)GARMENT_UPLOAD_BYTES,base));
    assert(!garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES));
    for (unsigned i=0;i<5;i++) {
        const uint32_t *words=(const void *)(image+fixups[i].descriptor_offset);
        assert(((uint64_t)words[0]<<8 | (uint64_t)(words[1]&255)<<40)==base+fixups[i].texture_offset);
        assert((words[1]&~255u)==original[i][1]);
        assert(!memcmp(words+2,original[i]+2,6*sizeof(uint32_t)));
    }
    before=garment_upload_hash(image,(size_t)GARMENT_UPLOAD_BYTES);
    assert(texture_descriptors_relocate(image,(size_t)GARMENT_UPLOAD_BYTES,base)==4);
    assert(garment_upload_hash(image,(size_t)GARMENT_UPLOAD_BYTES)==before);
    free(image); puts("texture descriptors: bounded relocation, preserved layout bits, atomic plan refusal and rebase rejection passed"); return 0;
}

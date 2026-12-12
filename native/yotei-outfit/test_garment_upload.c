#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "garment_upload.h"
static void hashes(uint8_t *image) {
    struct garment_upload_header *header=(void *)image;
    const size_t table=header->count*sizeof(struct garment_upload_section),start=sizeof(*header)+table;
    header->table_hash=garment_upload_hash(image+sizeof(*header),table);
    header->payload_hash=garment_upload_hash(image+start,(size_t)GARMENT_UPLOAD_BYTES-start);
}
int main(int argc,char **argv) {
    uint8_t *image=calloc(1,(size_t)GARMENT_UPLOAD_BYTES); assert(image);
    if (argc==2) {
        FILE *file=fopen(argv[1],"rb"); assert(file);
        assert(fread(image,1,(size_t)GARMENT_UPLOAD_BYTES,file)==GARMENT_UPLOAD_BYTES && fgetc(file)==EOF);
        fclose(file); assert(!garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES));
        puts("garment upload: actual packed image accepted by native parser"); free(image); return 0;
    }
    struct garment_upload_header *header=(void *)image;
    memcpy(header->magic,"YOGPU01\0",8); header->version=1; header->count=2;
    header->file_bytes=header->allocation_bytes=GARMENT_UPLOAD_BYTES;
    struct garment_upload_section *sections=(void *)(image+sizeof(*header));
    memcpy(sections[0].name,"positions",10); sections[0].offset=4096; sections[0].size=256;
    sections[0].kind=1; sections[0].alignment=256;
    memcpy(sections[1].name,"basecolor",10); sections[1].offset=8192; sections[1].size=4096;
    sections[1].kind=2; sections[1].alignment=4096;
    for (unsigned i=0;i<2;i++) sections[i].hash=garment_upload_hash(image+sections[i].offset,(size_t)sections[i].size);
    hashes(image); assert(!garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES));
    assert(garment_upload_validate(image,47)==1);
    header->count=17; assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==1); header->count=2;
    image[4096]^=1; assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==2);
    hashes(image); assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==5);
    image[4096]^=1; hashes(image);
    sections[1].offset=4096; hashes(image); assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==4);
    sections[1].offset=8192; sections[1].size=UINT64_MAX; hashes(image);
    assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==4); sections[1].size=4096;
    sections[1].offset=8193; hashes(image); assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==4);
    sections[1].offset=8192; sections[1].alignment=256; hashes(image);
    assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==4); sections[1].alignment=4096;
    memcpy(sections[1].name,"positions",10); hashes(image);
    assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==3);
    memcpy(sections[1].name,"basecolor",10); sections[1].name[0]='/'; hashes(image);
    assert(garment_upload_validate(image,(size_t)GARMENT_UPLOAD_BYTES)==3);
    free(image); puts("garment upload: checksum, duplicate-name, overlap, alignment and overflow refusals passed"); return 0;
}

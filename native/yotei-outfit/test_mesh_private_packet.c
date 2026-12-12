#include <assert.h>
#include <stdio.h>
#include "mesh_private_packet.h"
int main(int argc,char **argv) {
    assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);
    uint8_t original[MESH_PRIVATE_BYTES],data[MESH_PRIVATE_BYTES];
    assert(fread(original,1,sizeof(original),f)==sizeof(original) && fgetc(f)==EOF);fclose(f);
    const uint64_t base=UINT64_C(0xb499f20000);memcpy(data,original,sizeof(data));
    uint32_t packet_indices;memcpy(&packet_indices,original+0x74,4);const uint32_t triangles=packet_indices/3;
    assert(!mesh_private_prepare(data,sizeof(data),base));
    for (unsigned lod=0;lod<6;lod++) {
        const uint8_t *mesh=data+lod*512,*before=original+lod*512;
        assert(mesh_private_q(mesh,0x10)==base+0x600000);
        assert(mesh_private_q(mesh,0x58)==base+mesh_private_q(before,0x58));
        assert(mesh_private_q(mesh,0x60)==base+MESH_PRIVATE_OFFSET+lod*512+0xd0);
        assert(mesh_private_q(mesh,0x68)==base+MESH_PRIVATE_OFFSET+lod*512+0x180);
        assert(!(mesh_private_q(mesh,0x18)&MESH_PRIVATE_UNRESIDENT));
        assert((mesh_private_q(mesh,0x18)&0xffffff)==triangles);
        for (unsigned i=0;i<7;i++) {
            uint32_t words[4],old[4];memcpy(words,mesh+0x180+i*16,16);memcpy(old,before+0x180+i*16,16);
            const uint64_t pointer=base+mesh_private_q(before,0xd0+i*24);
            assert(mesh_private_q(mesh,0xd0+i*24)==pointer);
            assert(words[0]==(uint32_t)pointer && (words[1]&0xffff)==(pointer>>32));
            assert((words[1]&0xffff0000)==old[1] && words[2]==old[2] && words[3]==old[3]);
        }
    }
    for (unsigned lod=0;lod<6;lod++) {
        uint8_t *mesh=data+lod*512,source[0xd0],before[512];
        memcpy(source,original+lod*512,sizeof(source));source[0x48]=(uint8_t)(0x4b+lod);source[0x49]=0x9f;
        uint32_t source_indices;memcpy(&source_indices,source+0x74,4);
        uint32_t triangles=source_indices/3;memcpy(source+0x18,&triangles,3);
        memcpy(before,mesh,sizeof(before));
        assert(!mesh_private_shadow_record(mesh,source,base,0x704000,lod));
        assert(!memcmp(mesh+0x48,source+0x48,8));
        uint32_t imported_count;memcpy(&imported_count,mesh+0x18,4);assert((imported_count&0xffffff)==triangles);
        assert(!(mesh_private_q(mesh,0x18)&MESH_PRIVATE_UNRESIDENT));
        assert(mesh_private_q(mesh,0x60)==base+0x704000+lod*512+0xd0);
        assert(mesh_private_q(mesh,0x68)==base+0x704000+lod*512+0x180);
        assert(!memcmp(mesh+0xd0,before+0xd0,168));assert(!memcmp(mesh+0x180,before+0x180,112));
    }
    memcpy(data,original,sizeof(data));assert(!mesh_private_prepare(data,sizeof(data),base));
    uint8_t unchanged[MESH_PRIVATE_BYTES];memcpy(unchanged,data,sizeof(data));
    assert(mesh_private_shadow_record(data,original,base,0x700000,0));
    assert(mesh_private_shadow_record(data,original,base,0x7f0000,0));
    assert(mesh_private_shadow_record(data,original,base,0x704000,6));
    assert(!memcmp(unchanged,data,sizeof(data)));
    /* The original inactive donor capture has an unset low24 triangle field;
     * the private record must still publish its own nonzero imported count. */
    memcpy(data,original,sizeof(data));assert(!mesh_private_prepare(data,sizeof(data),base));
    assert(!mesh_private_shadow_record(data,original,base,0x704000,0));
    uint32_t imported_triangles;memcpy(&imported_triangles,data+0x18,4);
    assert((imported_triangles&0xffffff)==triangles);
    assert(!(mesh_private_q(data,0x18)&MESH_PRIVATE_UNRESIDENT));
    const uint64_t invalid[]={0,base+1,UINT64_C(0x1000000000000)-0x20000};
    for (unsigned i=0;i<3;i++) {
        memcpy(data,original,sizeof(data));assert(mesh_private_prepare(data,sizeof(data),invalid[i]));
        assert(!memcmp(data,original,sizeof(data)));
    }
    memcpy(data,original,sizeof(data));data[1000]^=1;
    uint8_t broken[MESH_PRIVATE_BYTES];memcpy(broken,data,sizeof(data));
    assert(mesh_private_prepare(data,sizeof(data),base));assert(!memcmp(data,broken,sizeof(data)));
    memcpy(data,original,sizeof(data));assert(mesh_private_prepare(data,sizeof(data)-1,base));
    assert(!memcmp(data,original,sizeof(data)));
    puts("private mesh C relocation/refusal checks passed");return 0;
}

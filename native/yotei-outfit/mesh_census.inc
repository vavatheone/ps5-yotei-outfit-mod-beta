/* Mode 49: read-only census of every mesh referenced by the hero's model groups:
 * vertex/index counts, stream pointers, residency and bounds. Never writes game memory. */
#define MESH_CENSUS_OUTPUT "/data/yotei-outfit/mesh-census.txt"
static int mesh_census_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0};
    if (model_configure(pid,base,&state,0)) return 1;
    uint64_t array=0; uint32_t count=0;
    if (rd(pid,state.model_source+0xc0,&array,8) || rd(pid,state.model_source+0xc8,&count,4) || !count || count>65536) {
        puts("MESH CENSUS mesh table refused"); return 1;
    }
    const unsigned bits=state.model_bits;
    uint64_t *effective=calloc((bits+63)/64,8);
    uint8_t *groups=malloc((size_t)bits*0x68);
    if (!effective || !groups || rd(pid,state.model_effective,effective,((bits+63)/64)*8)) { puts("MESH CENSUS bits refused"); return 1; }
    for (size_t off=0;off<(size_t)bits*0x68;) {
        size_t n=(size_t)bits*0x68-off>0x10000?0x10000:(size_t)bits*0x68-off;
        if (rd(pid,state.model_table+off,groups+off,n)) { puts("MESH CENSUS groups refused"); return 1; }
        off+=n;
    }
    FILE *out=fopen(MESH_CENSUS_OUTPUT ".tmp","w");
    if (!out) { puts("MESH CENSUS output refused"); return 1; }
    fprintf(out,"# source %#lx meshes %u groups %u\n",(unsigned long)state.model_source,count,bits);
    fprintf(out,"# g vis m mesh id nattr verts nidx resident idx attr0..6 bounds(x0 y0 z0 x1 y1 z1)\n");
    unsigned listed=0,resident=0; uint64_t rv=0,allv=0;
    for (unsigned g=0;g<bits;g++) {
        uint16_t range[2]; memcpy(range,groups+g*0x68+8,4);
        const unsigned vis=(unsigned)((effective[g/64]>>(g%64))&1);
        if (range[1]<=range[0] || range[1]>count) continue;
        if (range[1]-range[0]>256) { fprintf(out,"G %u wide range %u..%u\n",g,range[0],range[1]); continue; }
        for (unsigned m=range[0];m<range[1];m++) {
            uint64_t mesh=0; uint8_t header[0x80]; uint16_t nattr=0; uint32_t nidx=0; uint64_t attrs=0,indices=0,id=0;
            if (rd(pid,array+(uint64_t)m*8,&mesh,8) || !skeleton_cpu_pointer(mesh) || rd(pid,mesh,header,sizeof(header))) {
                fprintf(out,"M %u %u %u %#lx unreadable\n",g,vis,m,(unsigned long)mesh); continue; }
            memcpy(&id,header,8); memcpy(&indices,header+0x58,8); memcpy(&attrs,header+0x60,8); memcpy(&nattr,header+0x70,2); memcpy(&nidx,header+0x74,4);
            float nb[6],off3[3],qs; memcpy(nb,header+0x20,24); memcpy(off3,header+0x38,12); memcpy(&qs,header+0x44,4);
            struct { uint64_t pointer; uint32_t format,gpu_format,stride,count; } attr[16]; memset(attr,0,sizeof(attr));
            if (nattr>16 || !skeleton_cpu_pointer(attrs) || rd(pid,attrs,attr,(size_t)nattr*24)) nattr=0;
            uint32_t verts=nattr?attr[0].count:0; uint8_t probe[8];
            int res=nattr && attr[0].pointer && !kernel_proc_copyout(pid,(intptr_t)attr[0].pointer,probe,8) &&
                (!nidx || (indices && !kernel_proc_copyout(pid,(intptr_t)indices,probe,8)));
            int valid=-1;
            if (res && verts && nidx) {
                uint16_t ix[256]; int16_t pp[64*4]; const unsigned ni=nidx<256?nidx:256, np=verts<64?verts:64; valid=1;
                if (kernel_proc_copyout(pid,(intptr_t)indices,ix,ni*2) || kernel_proc_copyout(pid,(intptr_t)attr[0].pointer,pp,np*8)) valid=-2;
                else {
                    for (unsigned k=0;k<ni;k++) if (ix[k]>=verts) { valid=0; break; }
                    unsigned in=0; for (unsigned k=0;k<np;k++) { int ok=1; for (unsigned c=0;c<3;c++) { float q=pp[k*4+c]/32767.0f; if (q<nb[c]-0.02f || q>nb[c+3]+0.02f) ok=0; } in+=ok; }
                    if (in*4<np*3) valid=valid?2:0;
                }
            }
            fprintf(out,"M %u %u %u %#lx %016lx %u %u %u %d %#lx V%d",g,vis,m,(unsigned long)mesh,(unsigned long)id,nattr,verts,nidx,res,(unsigned long)indices,valid);
            for (unsigned a=0;a<nattr && a<8;a++) fprintf(out," %u/%u/%u@%#lx",attr[a].format,attr[a].stride,attr[a].count,(unsigned long)attr[a].pointer);
            fprintf(out," B %.1f %.1f %.1f %.1f %.1f %.1f\n",nb[0]*qs+off3[0],nb[1]*qs+off3[1],nb[2]*qs+off3[2],nb[3]*qs+off3[0],nb[4]*qs+off3[1],nb[5]*qs+off3[2]);
            listed++; allv+=verts; if (res) { resident++; rv+=verts; }
        }
    }
    fclose(out); free(groups); free(effective);
    rename(MESH_CENSUS_OUTPUT ".tmp",MESH_CENSUS_OUTPUT);
    printf("MESH CENSUS: %u meshes listed, %u resident (%lu verts of %lu) -> %s\n",listed,resident,(unsigned long)rv,(unsigned long)allv,MESH_CENSUS_OUTPUT);
    return 0;
}

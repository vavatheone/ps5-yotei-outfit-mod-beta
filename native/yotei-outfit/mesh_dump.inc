/* Mode 41: read-only dump of every mesh in the hero's currently visible model
 * groups (header, attribute table, position + index streams). Used offline to
 * find Atsu's neck/head surface. Never writes game memory. */
#define MESH_DUMP_OUTPUT "/data/yotei-outfit/mesh-dump.bin"
#define MESH_DUMP_BUDGET (UINT64_C(96) << 20)
static int mesh_dump_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0};
    if (model_configure(pid,base,&state,0)) return 1;
    uint64_t array=0; uint32_t count=0;
    if (rd(pid,state.model_source+0xc0,&array,8) || rd(pid,state.model_source+0xc8,&count,4) || !count || count>65536) {
        puts("MESH DUMP mesh table refused"); return 1;
    }
    const unsigned bits=state.model_bits;
    uint64_t *effective=calloc((bits+63)/64,8);
    uint8_t *groups=malloc((size_t)bits*0x68);
    if (!effective || !groups || rd(pid,state.model_effective,effective,((bits+63)/64)*8)) { puts("MESH DUMP bits refused"); return 1; }
    for (size_t off=0;off<(size_t)bits*0x68;) {
        size_t n=(size_t)bits*0x68-off>0x10000?0x10000:(size_t)bits*0x68-off;
        if (rd(pid,state.model_table+off,groups+off,n)) { puts("MESH DUMP groups refused"); return 1; }
        off+=n;
    }
    FILE *out=fopen(MESH_DUMP_OUTPUT ".tmp","wb");
    if (!out) { puts("MESH DUMP output refused"); return 1; }
    fwrite("MESHDMP1",1,8,out);
    uint64_t total=0; unsigned meshes=0,visible=0,skipped=0;
    uint8_t *buffer=malloc(0x100000); uint8_t *seen=calloc(65536/8,1);
    for (unsigned g=0;g<bits;g++) {
        if (0) { uint16_t r[2]; memcpy(r,groups+g*0x68+8,4); printf("group %u bit %u meshes [%u,%u)\n",g,(unsigned)((effective[g/64]>>(g%64))&1),r[0],r[1]); }
        visible++;
        uint16_t range[2]; memcpy(range,groups+g*0x68+8,4);
        if (range[1]<=range[0] || range[1]>count || range[1]-range[0]>64) continue;
        for (unsigned m=range[0];m<range[1];m++) {
            uint64_t mesh=0; uint8_t header[0x80]; uint16_t nattr=0; uint32_t nidx=0; uint64_t attrs=0,indices=0;
            if (seen[m/8]&(1u<<(m%8))) continue;
            seen[m/8]|=(uint8_t)(1u<<(m%8));
            if (rd(pid,array+(uint64_t)m*8,&mesh,8) || !skeleton_cpu_pointer(mesh) || rd(pid,mesh,header,sizeof(header))) { skipped++; continue; }
            float nb[6],off3[3],qs; memcpy(nb,header+0x20,24); memcpy(off3,header+0x38,12); memcpy(&qs,header+0x44,4);
            const float zlo=nb[2]*qs+off3[2], zhi=nb[5]*qs+off3[2], xlo=nb[0]*qs+off3[0], xhi=nb[3]*qs+off3[0], ylo=nb[1]*qs+off3[1], yhi=nb[4]*qs+off3[1];
#ifdef MESH_DUMP_BODY
            /* whole-body capture: every mesh inside the character's volume */
            const int verbose=g<140 && qs>0 && qs<200 && zhi>-5 && zlo<190 && xlo>-60 && xhi<60 && ylo>-60 && yhi<60 && zhi-zlo<200;
#else
            const int verbose=qs>0 && qs<200 && zlo<152 && zhi>156 && xlo>-30 && xhi<30 && ylo>-30 && yhi<30 && zhi<200 && zlo>100;
#endif
            if (!verbose) continue;
            memcpy(&indices,header+0x58,8); memcpy(&attrs,header+0x60,8); memcpy(&nattr,header+0x70,2); memcpy(&nidx,header+0x74,4);
            if (!nattr || nattr>16 || !skeleton_cpu_pointer(attrs)) { if (verbose) printf("skip g%u m%u nattr=%u\n",g,m,nattr); skipped++; continue; }
            struct { uint64_t pointer; uint32_t format,gpu_format,stride,count; } attr[16];
            if (rd(pid,attrs,attr,(size_t)nattr*24)) { skipped++; continue; }
            int position=-1;
            for (unsigned a=0;a<nattr;a++) if (attr[a].format==66 && attr[a].stride==8) { position=(int)a; break; }
            if (verbose && position<0) printf("skip g%u m%u id=%016lx no position attr (n=%u f0=%u)\n",g,m,*(unsigned long *)header,nattr,attr[0].format);
            if (position<0 || !attr[position].count || attr[position].count>262144 || nidx>3*262144) { skipped++; continue; }
            const uint64_t pbytes=(uint64_t)attr[position].count*8, ibytes=(uint64_t)nidx*2;
            if (total+pbytes+ibytes>MESH_DUMP_BUDGET) { skipped++; continue; }
            uint8_t probe8[8];
            const int forced=verbose && !kernel_proc_copyout(pid,(intptr_t)attr[position].pointer,probe8,8) && !rd(pid,attr[position].pointer,probe8,8) && !rd(pid,attr[position].pointer+pbytes-8,probe8,8) &&
                (!nidx || (!rd(pid,indices,probe8,8) && !rd(pid,indices+ibytes-8,probe8,8)));
            if (!forced && (!torso_mapped(pid,attr[position].pointer,pbytes) || (nidx && !torso_mapped(pid,indices,ibytes)))) {
                skipped++; continue; }
            uint32_t rec[2]={g,m}; uint32_t sizes[2]={(uint32_t)pbytes,(uint32_t)ibytes};
            fwrite(rec,4,2,out); fwrite(&mesh,8,1,out); fwrite(groups+g*0x68,1,0x68,out); fwrite(header,1,sizeof(header),out);
            fwrite(&nattr,2,1,out); fwrite(attr,24,nattr,out); fwrite(sizes,4,2,out);
            for (int pass=0;pass<2;pass++) {
                const uint64_t from=pass?indices:attr[position].pointer, bytes=pass?ibytes:pbytes;
                for (uint64_t off=0;off<bytes;) {
                    const size_t n=bytes-off>0x100000?0x100000:(size_t)(bytes-off);
                    if (kernel_proc_copyout(pid,(intptr_t)(from+off),buffer,n) && rd(pid,from+off,buffer,n)) memset(buffer,0,n);
                    fwrite(buffer,1,n,out); off+=n;
                }
            }
#ifdef MESH_DUMP_BODY
            for (unsigned at=0;at<nattr;at++) {
                const uint64_t bytes=(uint64_t)attr[at].stride*attr[at].count;
                uint32_t sz=(bytes && bytes<(8u<<20) && attr[at].pointer)?(uint32_t)bytes:0;
                fwrite(&sz,4,1,out);
                for (uint64_t off=0;off<sz;) {
                    const size_t n=sz-off>0x100000?0x100000:(size_t)(sz-off);
                    if (kernel_proc_copyout(pid,(intptr_t)(attr[at].pointer+off),buffer,n) && rd(pid,attr[at].pointer+off,buffer,n)) memset(buffer,0,n);
                    fwrite(buffer,1,n,out); off+=n;
                }
                total+=sz;
            }
#endif
            total+=pbytes+ibytes; meshes++;
        }
    }
    fclose(out); free(buffer); free(groups); free(effective);
    rename(MESH_DUMP_OUTPUT ".tmp",MESH_DUMP_OUTPUT);
    printf("MESH DUMP: %u visible groups, %u meshes, %u skipped, %lu stream bytes -> %s\n",
        visible,meshes,skipped,(unsigned long)total,MESH_DUMP_OUTPUT);
    return 0;
}

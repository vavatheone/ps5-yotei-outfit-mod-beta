static int material_fixture_test(pid_t pid,uint64_t base,const struct resource_trace_session *session,
                                 struct resource_pool_memory *pool,uint8_t *image,int retain) {
    if (!garment_upload_owned(pid,session,pool->address)) return 1;
    const struct garment_upload_header *header=(const void *)image;
    const struct garment_upload_section *sections=(const void *)(image+sizeof(*header));
    for (unsigned i=0;i<header->count;i++) if (sections[i].offset+sections[i].size>MATERIAL_FIXTURE_OFFSET) return 1;
    struct outfit_control model={0};
    if (model_configure(pid,base,&model,0)) return 1;
    uint64_t groups=0,meshes=0;uint32_t count=0;uint16_t range[2];
    if (rd(pid,model.model_source+0x90,&groups,8) || rd(pid,groups+321*0x68+8,range,4) ||
        range[1]<=range[0] || range[1]-range[0]>80 || rd(pid,model.model_source+0xc0,&meshes,8) ||
        rd(pid,model.model_source+0xc8,&count,4) || range[1]>count) return 1;
    uint64_t source_mesh=0,source_shader=0;
    for (unsigned i=range[0];i<range[1];i++) {
        uint64_t mesh,shader,key;
        if (rd(pid,meshes+(uint64_t)i*8,&mesh,8) || rd(pid,mesh+0x10,&shader,8) || rd(pid,shader+0x18,&key,8)) return 1;
        if (key==UINT64_C(0x9a126470ff5945d7)) { source_mesh=mesh; source_shader=shader; break; }
    }
    if (!source_shader) return 1;
    uint8_t original[0xb0],again[0xb0],fx[0xc8],records[9*32],parameters[9*16],references[9*4],texture_template[0x48];
    uint32_t type=0;
    if (rd(pid,source_shader,original,sizeof(original))) return 1;
    memcpy(&type,original+0x10,4);
    if (type!=0x3da || gpu_pool_q(original,0x38)!=9 || gpu_pool_q(original,0x78)!=9) return 1;
    const uint64_t source_fx=gpu_pool_q(original,0x28);
    if (rd(pid,source_fx,fx,sizeof(fx))) return 1;
    memcpy(&type,fx+0x10,4);
    uint32_t parameter_count;memcpy(&parameter_count,fx+0xc0,4);
    if (type!=0x3d7 || fx[0x1c]>3 || parameter_count!=9 ||
        rd(pid,gpu_pool_q(original,0x30),records,sizeof(records)) ||
        rd(pid,gpu_pool_q(original,0x70),references,sizeof(references)) ||
        rd(pid,gpu_pool_q(fx,0xb8),parameters,sizeof(parameters))) return 1;
    for (unsigned i=0;i<9;i++) if (parameters[i*16+8]!=0xff || gpu_pool_q(records+i*32,0x10)) return 1;
    uint64_t default_texture=0,metadata=0,descriptors=0;uint32_t texture_count=0;
    if (rd(pid,base+0x6d8ab60,&default_texture,8) || !gpu_pool_cpu_pointer(default_texture) ||
        rd(pid,default_texture,texture_template,sizeof(texture_template)) ||
        rd(pid,base+RESOURCE_TRACE_ROOT+0xa0,&metadata,8) || rd(pid,base+RESOURCE_TRACE_ROOT+0xb8,&descriptors,8) ||
        rd(pid,base+RESOURCE_TRACE_ROOT+0xc0,&texture_count,4) || !texture_count || texture_count>65535) return 1;
    uint8_t formats[3],classes[3]; const uint32_t gpu_formats[]={169,177,175};
    for (unsigned i=0;i<3;i++) {
        const uint64_t pointer=gpu_pool_q(records+i*32,8);
        if (pointer<descriptors || pointer-descriptors>=(uint64_t)texture_count*32 || ((pointer-descriptors)&31)) return 1;
        uint8_t native[128],descriptor_bytes[32];uint32_t words[8];
        const uint64_t index=(pointer-descriptors)/32;
        if (rd(pid,metadata+index*128,native,128) || rd(pid,pointer,descriptor_bytes,32)) return 1;
        memcpy(words,descriptor_bytes,32);
        if (((words[1]>>20)&511)!=gpu_formats[i] || gpu_pool_q(native,0x18)!=gpu_pool_q(records+i*32,0)) return 1;
        formats[i]=native[9];classes[i]=native[10];
    }
    const struct garment_upload_section *fixup_section=texture_section(image,"texture-fixups");
    if (!fixup_section || fixup_section->size!=5*sizeof(struct texture_descriptor_fixup)) return 1;
    const struct texture_descriptor_fixup *fixups=(const void *)(image+fixup_section->offset);
    uint8_t fixture[0x800]={0},readback[0x800];
    const uint64_t shader=pool->address+MATERIAL_FIXTURE_OFFSET,own_records=shader+0x100,own_refs=shader+0x300,own_objects=shader+0x400;
    memcpy(fixture,original,sizeof(original));memcpy(fixture+0x100,records,sizeof(records));memcpy(fixture+0x300,references,sizeof(references));
    uint64_t value=UINT64_C(0x594f5445494d4154);memcpy(fixture+0x18,&value,8);
    value=UINT64_C(0x594f544549415432);memcpy(fixture+0x20,&value,8);
    memcpy(fixture+0x30,&own_records,8);memcpy(fixture+0x70,&own_refs,8);
    uint16_t sentinel;
    if (rd(pid,base+0x6e4cf78,&sentinel,2)) return 1;
    memcpy(fixture+0x88,&sentinel,2);
    for (unsigned i=0;i<5;i++) {
        uint8_t *object=fixture+0x400+i*0x50;
        memcpy(object,texture_template,sizeof(texture_template));
        memcpy(object+0x18,image+fixups[i].descriptor_offset,32);
        const unsigned role=fixups[i].format==169?0:fixups[i].format==177?1:2;
        uint32_t format;memcpy(&format,object+0x40,4);
        format=(format&~UINT32_C(0x00f0ff00))|((uint32_t)formats[role]<<8)|((uint32_t)classes[role]<<20);
        memcpy(object+0x40,&format,4);
        if (i<3) {
            uint8_t *record=fixture+0x100+i*32;
            value=UINT64_C(0x594f545458000000)+i;memcpy(record,&value,8);
            value=0;memcpy(record+8,&value,8);
            value=own_objects+i*0x50;memcpy(record+0x10,&value,8);
            memset(fixture+0x300+i*4,0,2);
        }
    }
    if (rd(pid,source_shader,again,sizeof(again)) || memcmp(original,again,sizeof(original)) ||
        !garment_upload_owned(pid,session,pool->address) ||
        wr(pid,shader,fixture,sizeof(fixture)) || rd(pid,shader,readback,sizeof(readback)) || memcmp(fixture,readback,sizeof(fixture))) return 1;
    struct resource_material_test material={0};
    material.register_fn=base+0x15b0790;material.unregister_fn=base+0x15b0d10;
    material.hero=model.model_hero;material.mesh_set=model.model_mesh;material.source_mesh=source_mesh;
    material.source_shader=source_shader;material.source_fx=source_fx;material.bank=fx[0x1c];material.count=9;
    material.sentinel=sentinel;uint16_t source_handle;memcpy(&source_handle,original+0x88,2);material.source_handle=source_handle;
    const uint8_t prologue[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56};uint8_t actual[8];
    const uint8_t unregister[]={0x55,0x48,0x89,0xe5,0x41,0x56,0x53,0x49};
    if (rd(pid,material.register_fn,actual,8) || memcmp(actual,prologue,8) ||
        rd(pid,material.unregister_fn,actual,8) || memcmp(actual,unregister,8) ||
        wr(pid,RESOURCE_POOL_STATE+offsetof(struct resource_pool_memory,material),&material,sizeof(material))) return 1;
    printf("MATERIAL private fixture: shader=%#lx source=%#lx FX=%#lx objects=5 external-slots=3\n",
        (unsigned long)shader,(unsigned long)source_shader,(unsigned long)source_fx);fflush(stdout);
    if (resource_pool_command(pid,session,retain?6u:4u,pool)) return 1;
    if (retain) printf("MATERIAL held status=%u verified=%u registered=%u handle=%#x source-handle=%#x bank-before=%u\n",
        pool->material.status,pool->material.verified,pool->material.registered,pool->material.handle,
        pool->material.source_handle,pool->material.bank_before);
    else printf("MATERIAL status=%u verified=%u registered=%u handle=%#x source-handle=%#x bank-free=%u->%u\n",
        pool->material.status,pool->material.verified,pool->material.registered,pool->material.handle,
        pool->material.source_handle,pool->material.bank_before,pool->material.bank_after);
    if (pool->material.status!=(retain?2u:3u) || !pool->material.verified || pool->material.registered!=(uint32_t)retain ||
        rd(pid,source_shader,again,sizeof(again)) || memcmp(original,again,sizeof(original)) ||
        rd(pid,shader,readback,sizeof(readback)) || memcmp(fixture+0x400,readback+0x400,5*0x50)) return 1;
    puts(retain?"MATERIAL independent registration retained for actor round trip":
        "MATERIAL native register/verify/unregister passed; source shader and five private texture records unchanged");
    return 0;
}

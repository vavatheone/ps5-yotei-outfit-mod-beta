/* Fresh actor/source/binding observation only. No replacement function called. */
#include "actor_binding_shared.h"
#include "resource_pool_memory.h"
static int actor_binding_read(pid_t pid,uint64_t address,uint8_t *bytes,size_t size) {
    for (size_t offset=0;offset<size;) {
        const size_t count=size-offset>16384?16384:size-offset;
        if (rd(pid,address+offset,bytes+offset,count)) return 1;
        offset+=count;
    }
    return 0;
}
/* Inputs dereferenced by native renderer publication, observed without calling
 * any title method. Readability is evidence, not a frame/lifetime guarantee. */
struct actor_renderer_info {
    uint64_t metadata,owner,vtable,getter,table,row,reference;
    int32_t slot;
    uint32_t metadata_flags;
    uint8_t manager_flags,getter_code[6],scalar[4],row_bytes[16];
    unsigned owner_readable,row_readable;
};
struct actor_mesh_template {
    uint8_t header[0xd0],attributes[16*24],descriptors[64*16];
    uint16_t attribute_count;
    uint8_t descriptor_count;
};
static void actor_info_hex(FILE *out,const uint8_t *bytes,size_t count) {
    for (size_t i=0;i<count;i++) fprintf(out,"%02x",bytes[i]);
}
#include "actor_texture_capture.h"
#include "actor_draw_matrices.inc"
#include "actor_texture_plans.inc"
static void actor_texture_json(FILE *out,const struct actor_texture_capture *capture) {
    fprintf(out,"{\"shader\":\"%#lx\",\"consistent_reread\":%s,\"slots\":[",
        (unsigned long)capture->shader,capture->valid?"true":"false");
    for (unsigned i=0;capture->valid && i<9;i++) {
        uint32_t words[8];memcpy(words,capture->descriptors[i],sizeof(words));
        uint16_t texture_index;memcpy(&texture_index,capture->references+i*4,2);
        fprintf(out,"%s{\"slot\":%u,\"texture_index\":%u,\"key\":\"%#lx\",\"parameter_hex\":\"",i?",":"",i,texture_index,
            (unsigned long)gpu_pool_q(capture->records[i],0));
        actor_info_hex(out,capture->parameters[i],16);
        fprintf(out,"\",\"record_hex\":\"");actor_info_hex(out,capture->records[i],32);
        fprintf(out,"\",\"descriptor_hex\":\"");actor_info_hex(out,capture->descriptors[i],32);
        fprintf(out,"\",\"object_hex\":\"");
        if (gpu_pool_q(capture->records[i],0x10)) actor_info_hex(out,capture->objects[i],sizeof(capture->objects[i]));
        fprintf(out,"\",\"gpu_format\":%u,\"texture_address\":\"%#lx\"}",(words[1]>>20)&511,
            (unsigned long)(((uint64_t)(words[1]&255)<<40)|((uint64_t)words[0]<<8)));
    }
    fprintf(out,"]}");
}
static int actor_renderer_read(pid_t pid,uint64_t base,uint64_t manager,struct actor_renderer_info *r) {
    memset(r,0,sizeof(*r));
    if (rd(pid,manager+0xc8,&r->metadata,8) || !gpu_pool_cpu_pointer(r->metadata) ||
        rd(pid,r->metadata+0xc,&r->metadata_flags,4) || rd(pid,manager+0x38,&r->manager_flags,1) ||
        rd(pid,manager+0x3c,&r->slot,4) || rd(pid,manager+0x68,&r->owner,8) ||
        rd(pid,manager+0x30,&r->reference,8) || rd(pid,base+0x7150f20+0x148,&r->table,8)) return 1;
    if (gpu_pool_cpu_pointer(r->owner) && !rd(pid,r->owner,&r->vtable,8) &&
        r->vtable && r->vtable<=UINT64_MAX-0x30 && !rd(pid,r->vtable+0x28,&r->getter,8) &&
        r->getter && !rd(pid,r->getter,r->getter_code,6) &&
        !rd(pid,r->owner+0x508,r->scalar,4)) r->owner_readable=1;
    if (r->slot>=0 && r->table && r->table<=UINT64_MAX-(uint64_t)r->slot*80-16) {
        r->row=r->table+(uint64_t)r->slot*80;
        if (!rd(pid,r->row,r->row_bytes,16)) r->row_readable=1;
    }
    return 0;
}
static int actor_binding_info_main(pid_t pid,uint64_t base) {
    struct outfit_control model={0};
    if (model_configure(pid,base,&model,0)) return 1;
    uint64_t sec,usec,end_sec,end_usec;int status;
    if (torso_identity(pid,&sec,&usec,&status)) return 1;
    uint64_t groups=0,meshes=0,shader=0,source_mesh=0;uint16_t range[2];uint32_t meshes_count=0;
    if (rd(pid,model.model_source+0x90,&groups,8) || rd(pid,groups+321*0x68+8,range,4) ||
        range[1]<=range[0] || range[1]-range[0]>80 || rd(pid,model.model_source+0xc0,&meshes,8) ||
        rd(pid,model.model_source+0xc8,&meshes_count,4) || range[1]>meshes_count) { puts("ACTOR binding source-range read refused");return 1; }
    for (unsigned i=range[0];i<range[1];i++) {
        uint64_t mesh,pointer,key;
        if (rd(pid,meshes+(uint64_t)i*8,&mesh,8) || rd(pid,mesh+0x10,&pointer,8) || rd(pid,pointer+0x18,&key,8)) { puts("ACTOR binding source-mesh read refused");return 1; }
        if (key==UINT64_C(0x9a126470ff5945d7)) { shader=pointer;source_mesh=mesh;break; }
    }
    if (!shader) { puts("ACTOR binding source shader not found");return 1; }
    uint16_t node_range[2];uint64_t local_word=0,effective_word=0,active_bits=0;
    unsigned active_nodes=0;
    if (rd(pid,groups+321*0x68+0x1e,node_range,4) || node_range[0]>node_range[1] || node_range[1]>1795 ||
        rd(pid,model.model_local+(321/64)*8,&local_word,8) ||
        rd(pid,model.model_effective+(321/64)*8,&effective_word,8) || rd(pid,model.model_mesh+0x18,&active_bits,8)) return 1;
    for (unsigned i=node_range[0];i<node_range[1];i++) {
        uint64_t word=0;if (rd(pid,active_bits+(i/64)*8,&word,8)) return 1;
        active_nodes+=(unsigned)((word>>(i%64))&1);
    }
    printf("ACTOR donor group321 local=%u effective=%u active-nodes=%u/%u\n",
        (unsigned)((local_word>>(321%64))&1),(unsigned)((effective_word>>(321%64))&1),active_nodes,(unsigned)(node_range[1]-node_range[0]));
    /* Read-only survey: which groups currently own active render nodes. The
     * active-node bitmap is observed, not interpreted as a verified draw list. */
    unsigned total_active=0,active_groups=0;char group_summary[1024]={0};size_t summary_used=0;
    for (unsigned i=0;i<1795;i++) {
        uint64_t word=0;if (rd(pid,active_bits+(i/64)*8,&word,8)) return 1;
        total_active+=(unsigned)((word>>(i%64))&1);
    }
    for (unsigned g=0;g<1224;g++) {
        uint16_t range[2];uint64_t key=0;unsigned active=0;
        if (rd(pid,groups+(uint64_t)g*0x68+0x1e,range,4) || rd(pid,groups+(uint64_t)g*0x68,&key,8)) return 1;
        if (range[0]>=range[1] || range[1]>1795) continue;
        for (unsigned i=range[0];i<range[1];i++) {
            uint64_t word=0;if (rd(pid,active_bits+(i/64)*8,&word,8)) return 1;
            active+=(unsigned)((word>>(i%64))&1);
        }
        if (!active) continue;
        active_groups++;
        char row[128];const int n=snprintf(row,sizeof(row),
            "%s{\"group\":%u,\"key\":\"%#lx\",\"nodes\":[%u,%u],\"active\":%u}",summary_used?",":"",g,(unsigned long)key,
            (unsigned)range[0],(unsigned)range[1],active);
        if (n>0 && (size_t)n<sizeof(row) && (size_t)n<sizeof(group_summary)-summary_used) {
            memcpy(group_summary+summary_used,row,(size_t)n+1);summary_used+=(size_t)n;
        }
    }
    printf("ACTOR active render nodes=%u in %u groups\n",total_active,active_groups);
    /* Read-only: the renderer-owned draw instance table (hero+0x2e8 -> +0xd70).
     * Group activation ANDs its +0xa8..+0xd0 words; 0x142ba70 matches entries
     * by owner+0xa8 and renders rows of 0xf0 bytes. Nothing is written. */
    uint64_t render_owner=0,instance_table=0,instance_header=0,instance_rows=0;uint32_t instance_count=0;
    if (rd(pid,model.model_hero+0x2e8,&render_owner,8) || !render_owner ||
        rd(pid,render_owner+0xd70,&instance_table,8) || !instance_table ||
        rd(pid,instance_table,&instance_header,8) || rd(pid,instance_header+0x20,&instance_count,4) ||
        instance_count>4096 || rd(pid,instance_table+8,&instance_rows,8)) {
        puts("ACTOR render instance table unavailable");return 1;
    }
    uint64_t group_mask[6];unsigned masked_rows=0;
    if (rd(pid,instance_table+0xa8,group_mask,sizeof(group_mask))) return 1;
    for (unsigned i=0;i<6;i++) masked_rows+=(unsigned)__builtin_popcountll(group_mask[i]);
    printf("ACTOR render instances=%u enabled-mask-bits=%u (words %#lx %#lx %#lx %#lx %#lx %#lx)\n",instance_count,masked_rows,
        (unsigned long)group_mask[0],(unsigned long)group_mask[1],(unsigned long)group_mask[2],
        (unsigned long)group_mask[3],(unsigned long)group_mask[4],(unsigned long)group_mask[5]);
    unsigned donor_rows=0,listed=0;char instance_summary[6144]={0};size_t instance_used=0;
    for (unsigned i=0;i<instance_count;i++) {
        uint8_t row[0xf0];if (rd(pid,instance_rows+(uint64_t)i*0xf0,row,sizeof(row))) return 1;
        /* Row layout is observed, not decoded: dump the first qwords and the
         * +0xd0..+0xe0 words that the native setters above write. */
        uint64_t words[4];memcpy(words,row,sizeof(words));
        uint32_t tail[4];memcpy(tail,row+0xd0,sizeof(tail));
        /* row+8 is a 0x50-byte node record (node+0x40 geometry per the LOD
         * audit); row+0x10 observed geometry. Compare node geometry/shader key
         * with the donor chain through the node, not by raw row words. */
        uint64_t node_geometry=0,geometry_key=0;unsigned matches_donor=0;
        const uint64_t node=words[1],geometry=words[2];
        if (gpu_pool_cpu_pointer(node) && !rd(pid,node+0x40,&node_geometry,8) && node_geometry==geometry &&
            gpu_pool_cpu_pointer(geometry) && !rd(pid,geometry+0xe8,&geometry_key,8) && geometry_key==UINT64_C(0x9a126470ff5945d7)) matches_donor=1;
        /* Six mask words cover384 indices; do not infer later row states. */
        const unsigned enabled=i<384?(unsigned)((group_mask[i/64]>>(i%64))&1):0;
        donor_rows+=matches_donor;
        if ((matches_donor || enabled || listed<4) && listed<40 && instance_used<sizeof(instance_summary)-240) {
            char entry[240];const int n=snprintf(entry,sizeof(entry),
                "%s{\"row\":%u,\"enabled\":%u,\"q\":[\"%#lx\",\"%#lx\",\"%#lx\",\"%#lx\"],\"geometry_key\":\"%#lx\",\"d0\":[\"%#x\",\"%#x\",\"%#x\",\"%#x\"],\"donor\":%u}",
                listed?",":"",i,enabled,(unsigned long)words[0],(unsigned long)words[1],(unsigned long)words[2],(unsigned long)words[3],
                (unsigned long)geometry_key,tail[0],tail[1],tail[2],tail[3],matches_donor);
            if (n>0 && (size_t)n<sizeof(entry)) { memcpy(instance_summary+instance_used,entry,(size_t)n+1);instance_used+=(size_t)n;listed++; }
        }
    }
    printf("ACTOR render rows referencing donor mesh/shader directly=%u\n",donor_rows);
    /* Read-only: the renderer's submitted-draw table at owner+0xa8/+0xb8. The
     * draw packer 0xc42b10 stores binding entry(+8), geometry(+0x10) and node
     * (+0x18) per 0x80-byte row; row count is +0xb8. Compare entry definitions
     * with the actor manager's 32-byte binding rows, which the preview edits. */
    uint64_t draw_rows=0;uint32_t draw_count=0;unsigned draw_listed=0,donor_draws=0;
    char draw_summary[4096]={0};size_t draw_used=0;
    const unsigned draw_table_readable=!rd(pid,render_owner+0xa8,&draw_rows,8) &&
        !rd(pid,render_owner+0xb8,&draw_count,4) && draw_count<=4096;
    if (!draw_table_readable) { draw_rows=0;draw_count=0;puts("ACTOR candidate submitted-draw layout does not match this owner"); }
    uint64_t manager_for_draws=0,entries_for_draws=0;
    if (rd(pid,model.model_hero+0x2d8,&manager_for_draws,8) || rd(pid,manager_for_draws+0x70,&entries_for_draws,8)) return 1;
    for (unsigned i=0;i<draw_count && draw_rows;i++) {
        uint8_t row[0x80];if (rd(pid,draw_rows+(uint64_t)i*0x80,row,sizeof(row))) return 1;
        const uint64_t entry=gpu_pool_q(row,8),geometry=gpu_pool_q(row,0x10),node=gpu_pool_q(row,0x18);
        uint64_t definition=0,current_shader=0;unsigned donor=0;
        if (gpu_pool_cpu_pointer(entry) && entry>=entries_for_draws && entry<entries_for_draws+(uint64_t)16552*32 &&
            !rd(pid,entry,&definition,8) && !rd(pid,entry+8,&current_shader,8) && current_shader==shader) donor=1;
        donor_draws+=donor;
        if ((donor || draw_listed<6) && draw_listed<48 && draw_used<sizeof(draw_summary)-200) {
            char item[200];const int n=snprintf(item,sizeof(item),
                "%s{\"draw\":%u,\"key\":\"%#lx\",\"entry\":\"%#lx\",\"entry_index\":%ld,\"definition\":\"%#lx\",\"geometry\":\"%#lx\",\"node\":\"%#lx\",\"donor\":%u}",
                draw_listed?",":"",i,(unsigned long)gpu_pool_q(row,0),(unsigned long)entry,
                donor?(long)((entry-entries_for_draws)/32):-1L,(unsigned long)definition,(unsigned long)geometry,(unsigned long)node,donor);
            if (n>0 && (size_t)n<sizeof(item)) { memcpy(draw_summary+draw_used,item,(size_t)n+1);draw_used+=(size_t)n;draw_listed++; }
        }
    }
    printf("ACTOR submitted draws=%u donor-entry draws=%u\n",draw_count,donor_draws);
    /* Read-only donor texture-slot capture: reads the donor shader's own texture
     * parameter records/objects and the FX parameter array. Used to confirm the
     * real slot order (basecolor/normal/occlusion) and per-slot format bytes,
     * since the private material assumes slot0=BC1 basecolor. */
    struct actor_texture_capture donor_textures,private_textures;
    actor_texture_read(pid,shader,0,&donor_textures);
    struct actor_binding_state retained={0};
    struct resource_pool_memory retained_pool={0};
    uint64_t private_shader=0,private_base=0;
    if (!rd(pid,ACTOR_BINDING_STATE,&retained,sizeof(retained)) && retained.magic==ACTOR_BINDING_MAGIC &&
        retained.source_shader==shader && !rd(pid,RESOURCE_POOL_STATE,&retained_pool,sizeof(retained_pool)) &&
        retained_pool.magic==RESOURCE_POOL_MAGIC && retained_pool.owned_pages==64 && retained_pool.mapped_pages==64 &&
        retained_pool.material.registered && retained_pool.material.source_shader==shader && retained_pool.address &&
        retained_pool.address<UINT64_C(0x1000000000000)-0x800000 &&
        retained.private_shader==retained_pool.address+MATERIAL_FIXTURE_OFFSET) {
        private_shader=retained.private_shader;private_base=retained_pool.address;
    }
    actor_texture_read(pid,private_shader,private_base,&private_textures);
    printf("ACTOR texture captures consistent: donor=%u retained-private=%u\n",donor_textures.valid,private_textures.valid);
    uint64_t manager=0,definition=0,entries=0,fx=0;
    uint32_t count=0,callbacks=0,runtime_parameters=0;
    if (rd(pid,model.model_hero+0x2d8,&manager,8) || !gpu_pool_cpu_pointer(manager) ||
        rd(pid,manager+0x48,&definition,8) || rd(pid,definition+8,&count,4) || !count || count>65536 ||
        rd(pid,manager+0x70,&entries,8) || !gpu_pool_cpu_pointer(entries) || rd(pid,shader+0x28,&fx,8) ||
        rd(pid,fx+0x88,&callbacks,4) || callbacks>128 || rd(pid,fx+0xe0,&runtime_parameters,4)) {
        printf("ACTOR binding manager preflight refused manager=%#lx definition=%#lx entries=%#lx count=%u callbacks=%u\n",
            (unsigned long)manager,(unsigned long)definition,(unsigned long)entries,count,callbacks);return 1;
    }
    const size_t bytes=(size_t)count*32;
    uint8_t *snapshot=malloc(bytes),*check=malloc(bytes);int result=1;
    struct actor_mesh_template *templates=NULL;
    unsigned failed_index=UINT32_MAX;const char *stage="binding snapshot";
    if (!snapshot || !check || actor_binding_read(pid,entries,snapshot,bytes)) goto done;
    uint32_t matched[256],matches=0,zero=0,different=0;
    for (unsigned i=0;i<count;i++) {
        stage="source-definition row";failed_index=i;
        const uint64_t entry_definition=gpu_pool_q(snapshot+(size_t)i*32,0);uint64_t original=0;
        if (!gpu_pool_cpu_pointer(entry_definition) || rd(pid,entry_definition+0x10,&original,8)) goto done;
        if (original!=shader) continue;
        if (matches==256) goto done;
        matched[matches++]=i;
        const uint64_t current=gpu_pool_q(snapshot+(size_t)i*32,8);
        if (!current) zero++;else if (current!=shader) different++;
    }
    stage="mesh draw templates";
    templates=calloc(matches?matches:1,sizeof(*templates));if (!templates) goto done;
    for (unsigned i=0;i<matches;i++) {
        struct actor_mesh_template *t=&templates[i];
        const uint64_t mesh=gpu_pool_q(snapshot+(size_t)matched[i]*32,0);
        if (rd(pid,mesh,t->header,sizeof(t->header))) goto done;
        memcpy(&t->attribute_count,t->header+0x70,2);t->descriptor_count=t->header[0x7c];
        if (!t->attribute_count || t->attribute_count>16 || t->descriptor_count>64 ||
            rd(pid,gpu_pool_q(t->header,0x60),t->attributes,(size_t)t->attribute_count*24) ||
            (t->descriptor_count && rd(pid,gpu_pool_q(t->header,0x68),t->descriptors,(size_t)t->descriptor_count*16))) goto done;
    }
    struct actor_draw_matrix_capture draw_matrices;
    actor_draw_matrices_read(pid,manager,model.model_hero,snapshot,count,&draw_matrices);
    printf("ACTOR native draw matrix inputs: chains=%u stable=%u samples=%u (not a GPU skin-palette proof)\n",
        draw_matrices.chains_readable,draw_matrices.identity_stable,draw_matrices.count);
    uint64_t owner=0,manager_after=0,entries_after=0;
    uint64_t callback_objects[128],callback_vtables[128],callback_methods[128],callback_table=0;
    stage="effect callback table";
    if (callbacks && rd(pid,fx+0x90,&callback_table,8)) goto done;
    for (unsigned i=0;i<callbacks;i++) {
        if (rd(pid,callback_table+(uint64_t)i*8,&callback_objects[i],8) ||
            !gpu_pool_cpu_pointer(callback_objects[i]) || rd(pid,callback_objects[i],&callback_vtables[i],8) ||
            rd(pid,callback_vtables[i]+0x20,&callback_methods[i],8)) goto done;
    }
    struct actor_texture_plans texture_plans;
    actor_texture_plans_read(pid,fx,callback_objects,callbacks,&texture_plans);
    printf("ACTOR compiled texture binding plans: effects=%u stable=%u\n",texture_plans.count,texture_plans.table_stable);
    uint8_t resource_call[5]={0},texture_call[5]={0},vertex_call[5]={0},transform_call[5]={0},emitter_entry[20]={0};
    uint64_t input_get_tid=0;
    const unsigned diagnostic_code_readable=!rd(pid,base+RESOURCE_TRACE_SITE,resource_call,5) &&
        !rd(pid,base+0x13da98d,texture_call,5) && !rd(pid,base+0x13db5e8,vertex_call,5) &&
        !rd(pid,base+0xc42bef,transform_call,5) && !rd(pid,base+0xc42b10,emitter_entry,20) &&
        !rd(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,get_tid),&input_get_tid,8);
    uint64_t original_meshes[6]={0};unsigned native_primary=0;
    if (count>=4288 && !rd(pid,meshes+(uint64_t)4282*8,original_meshes,sizeof(original_meshes)))
        for (unsigned i=0;i<6;i++) if (gpu_pool_q(snapshot+(size_t)(4282+i)*32,0)==original_meshes[i]) native_primary++;
    struct actor_renderer_info renderer,renderer_after;
    stage="renderer publication inputs";
    if (actor_renderer_read(pid,base,manager,&renderer)) goto done;
    stage="snapshot identity/reread";
    if (actor_binding_read(pid,entries,check,bytes) || memcmp(snapshot,check,bytes) ||
        rd(pid,base+OUTFIT_HERO_GLOBAL,&owner,8) || owner!=model.model_hero ||
        rd(pid,owner+0x2d8,&manager_after,8) || manager_after!=manager ||
        rd(pid,manager+0x70,&entries_after,8) || entries_after!=entries ||
        actor_renderer_read(pid,base,manager,&renderer_after) ||
        torso_identity(pid,&end_sec,&end_usec,&status) || sec!=end_sec || usec!=end_usec) goto done;
    FILE *out=fopen("/data/yotei-outfit/actor-binding-info.json","w");if (!out) goto done;
    fprintf(out,"{\"pid\":%d,\"start_sec\":%lu,\"start_usec\":%lu,\"read_only\":true,\"hero\":\"%#lx\",\"mesh_set\":\"%#lx\","
        "\"source\":\"%#lx\",\"source_mesh\":\"%#lx\",\"source_shader\":\"%#lx\",\"shader_manager\":\"%#lx\","
        "\"binding_entries\":\"%#lx\",\"binding_count\":%u,\"effect\":\"%#lx\",\"effect_callbacks\":%u,"
        "\"effect_runtime_parameters\":%u,\"donor_group\":{\"index\":321,\"local_flag\":%u,\"effective_flag\":%u,"
        "\"node_begin\":%u,\"node_end\":%u,\"active_nodes\":%u},\"active_render_nodes\":%u,\"active_groups\":[%s],"
        "\"render_instances\":{\"owner\":\"%#lx\",\"table\":\"%#lx\",\"rows\":\"%#lx\",\"count\":%u,\"enabled_mask_bits\":%u,"
        "\"mask\":[\"%#lx\",\"%#lx\",\"%#lx\",\"%#lx\",\"%#lx\",\"%#lx\"],\"donor_rows\":%u,\"sample\":[%s]},"
        "\"submitted_draws\":{\"candidate_layout_readable\":%u,\"rows\":\"%#lx\",\"count\":%u,\"donor_entry_draws\":%u,\"sample\":[%s]},"
        "\"matches\":[",
        (int)pid,(unsigned long)sec,(unsigned long)usec,
        (unsigned long)model.model_hero,(unsigned long)model.model_mesh,(unsigned long)model.model_source,(unsigned long)source_mesh,
        (unsigned long)shader,(unsigned long)manager,(unsigned long)entries,count,(unsigned long)fx,callbacks,runtime_parameters,
        (unsigned)((local_word>>(321%64))&1),(unsigned)((effective_word>>(321%64))&1),
        (unsigned)node_range[0],(unsigned)node_range[1],active_nodes,total_active,group_summary,
        (unsigned long)render_owner,(unsigned long)instance_table,(unsigned long)instance_rows,instance_count,masked_rows,
        (unsigned long)group_mask[0],(unsigned long)group_mask[1],(unsigned long)group_mask[2],
         (unsigned long)group_mask[3],(unsigned long)group_mask[4],(unsigned long)group_mask[5],donor_rows,instance_summary,
         draw_table_readable,(unsigned long)draw_rows,draw_count,donor_draws,draw_summary);
    for (unsigned i=0;i<matches;i++) {
        const uint8_t *entry=snapshot+(size_t)matched[i]*32;
        fprintf(out,"%s{\"index\":%u,\"definition\":\"%#lx\",\"current_shader\":\"%#lx\",\"raw\":\"",i?",":"",matched[i],
            (unsigned long)gpu_pool_q(entry,0),(unsigned long)gpu_pool_q(entry,8));
        for (unsigned j=0;j<32;j++) fprintf(out,"%02x",entry[j]);
        const struct actor_mesh_template *t=&templates[i];
        fprintf(out,"\",\"mesh_template\":{\"header\":\"");actor_info_hex(out,t->header,sizeof(t->header));
        fprintf(out,"\",\"attribute_count\":%u,\"attributes\":\"",(unsigned)t->attribute_count);
        actor_info_hex(out,t->attributes,(size_t)t->attribute_count*24);
        fprintf(out,"\",\"descriptor_count\":%u,\"descriptors\":\"",(unsigned)t->descriptor_count);
        actor_info_hex(out,t->descriptors,(size_t)t->descriptor_count*16);fprintf(out,"\"}}");
    }
    fprintf(out,"],\"draw_matrix_inputs\":");actor_draw_matrices_json(out,&draw_matrices);
    fprintf(out,",\"texture_binding_plans\":");actor_texture_plans_json(out,&texture_plans);
    fprintf(out,",\"callbacks\":[");
    for (unsigned i=0;i<callbacks;i++) fprintf(out,"%s{\"object\":\"%#lx\",\"vtable\":\"%#lx\",\"method\":\"%#lx\",\"method_image\":\"%#lx\"}",
        i?",":"",(unsigned long)callback_objects[i],(unsigned long)callback_vtables[i],
        (unsigned long)callback_methods[i],(unsigned long)(callback_methods[i]-base));
    const int renderer_identity_stable=renderer.metadata==renderer_after.metadata && renderer.owner==renderer_after.owner &&
        renderer.vtable==renderer_after.vtable && renderer.getter==renderer_after.getter && renderer.table==renderer_after.table &&
        renderer.slot==renderer_after.slot && renderer.reference==renderer_after.reference &&
        renderer.metadata_flags==renderer_after.metadata_flags;
    fprintf(out,"],\"renderer_publication\":{\"metadata\":\"%#lx\",\"metadata_flags\":%u,\"deferred\":%s,"
        "\"manager_flags\":%u,\"slot\":%d,\"owner\":\"%#lx\",\"owner_vtable\":\"%#lx\",\"owner_type_getter\":\"%#lx\","
        "\"owner_readable\":%s,\"table\":\"%#lx\",\"row\":\"%#lx\",\"row_readable\":%s,"
        "\"reference\":\"%#lx\",\"identity_stable\":%s,\"owner_getter_code\":\"",
        (unsigned long)renderer.metadata,renderer.metadata_flags,(renderer.metadata_flags&0x20000)?"true":"false",
        (unsigned)renderer.manager_flags,(int)renderer.slot,(unsigned long)renderer.owner,(unsigned long)renderer.vtable,
        (unsigned long)renderer.getter,renderer.owner_readable?"true":"false",(unsigned long)renderer.table,
        (unsigned long)renderer.row,renderer.row_readable?"true":"false",(unsigned long)renderer.reference,
        renderer_identity_stable?"true":"false");
    for (unsigned i=0;i<6;i++) fprintf(out,"%02x",renderer.getter_code[i]);
    fprintf(out,"\",\"owner_scalar_raw\":\"");
    for (unsigned i=0;i<4;i++) fprintf(out,"%02x",renderer.scalar[i]);
    fprintf(out,"\",\"row_raw\":\"");
    for (unsigned i=0;i<16;i++) fprintf(out,"%02x",renderer.row_bytes[i]);
    fprintf(out,"\"},\"donor_textures\":");actor_texture_json(out,&donor_textures);
    fprintf(out,",\"retained_private_textures\":");actor_texture_json(out,&private_textures);
    fprintf(out,",\"diagnostic_ownership\":{\"actor_magic_valid\":%u,\"actor_hero\":\"%#lx\",\"bound\":%u,"
        "\"request\":%u,\"status\":%u,\"restored\":%u,\"pool_get_tid\":\"%#lx\",\"input_get_tid\":\"%#lx\","
        "\"native_primary_meshes\":%u,\"code_readable\":%u,\"resource_call\":\"",
        retained.magic==ACTOR_BINDING_MAGIC,(unsigned long)retained.hero,retained.bound,retained.request,retained.status,retained.restored,
        (unsigned long)retained_pool.get_tid,(unsigned long)input_get_tid,native_primary,diagnostic_code_readable);
    actor_info_hex(out,resource_call,5);fprintf(out,"\",\"texture_call\":\"");actor_info_hex(out,texture_call,5);
    fprintf(out,"\",\"vertex_call\":\"");actor_info_hex(out,vertex_call,5);
    fprintf(out,"\",\"transform_call\":\"");actor_info_hex(out,transform_call,5);
    fprintf(out,"\",\"emitter_entry\":\"");actor_info_hex(out,emitter_entry,20);fprintf(out,"\"}");
    fprintf(out,"}\n");const int failed=ferror(out);const int closed=fclose(out);
    printf("ACTOR binding hero=%#lx manager=%#lx count=%u source=%#lx matches=%u zero-current=%u different-current=%u FX-callbacks=%u\n",
        (unsigned long)model.model_hero,(unsigned long)manager,count,(unsigned long)shader,matches,zero,different,callbacks);
    result=failed || closed;
done:
    if (result) printf("ACTOR binding snapshot incomplete stage=%s index=%u\n",stage,failed_index);
    free(templates);free(check);free(snapshot);return result;
}

#if OUTFIT_SLOT_OVERRIDE_TEST && OUTFIT_ALPHA_BIND_TEST && OUTFIT_MESH_EQUIP_TEST
/* Material slot experiment: during the preview hold, cycle the private
 * shader's texture record SRD pointers through variants (donor texture or a
 * private 1x1 constant BC texture), screenshotting each from the host.
 * All original pointers are restored before the hold ends. Constant texels
 * live in the free gap after the alpha chain; SRDs after the alpha SRD. */
#ifndef OUTFIT_SLOT_DUMP_ONLY
#define OUTFIT_SLOT_DUMP_ONLY 0
#endif
#define SLOT_CONST_OFFSET UINT64_C(0x4fb000)
#define SLOT_SRD_OFFSET UINT64_C(0x600900)
#define SLOT_CONST_MAX 12u
_Static_assert(SLOT_CONST_OFFSET>=PRIVATE_ALPHA_OFFSET+PRIVATE_ALPHA_BYTES,"constants follow alpha");
_Static_assert(SLOT_CONST_OFFSET+SLOT_CONST_MAX*0x1000<=UINT64_C(0x600000),"constants precede fixture");
_Static_assert(SLOT_SRD_OFFSET+SLOT_CONST_MAX*32<=UINT64_C(0x601000),"SRDs precede actor snapshots");
enum { SLOT_KEEP=0, SLOT_DONOR=1, SLOT_CONST=2 };
struct slot_choice { uint8_t kind; uint8_t r,g,b,a; };
struct slot_variant { const char *name; uint8_t streams; uint8_t tile1; struct slot_choice slot[9]; };
#define K {SLOT_KEEP,0,0,0,0}
#define D {SLOT_DONOR,0,0,0,0}
#define C(r,g,b) {SLOT_CONST,r,g,b,255}
#ifndef OUTFIT_SLOT_EQUIP
#define OUTFIT_SLOT_EQUIP 0
#endif
#ifndef OUTFIT_SLOT_COMBO
#define OUTFIT_SLOT_COMBO 0
#endif
#ifndef OUTFIT_SLOT_PHYSICS
#define OUTFIT_SLOT_PHYSICS 0
#endif
#ifndef OUTFIT_COMBO_POOL
#define OUTFIT_COMBO_POOL 0
#endif
#ifndef OUTFIT_COMBO_SPLIT
#define OUTFIT_COMBO_SPLIT 0
#endif
#if OUTFIT_SLOT_COMBO && !defined(OUTFIT_SLOT_VARIANTS)
/* Red top + Chic Black and White skirt: streams/textures/alpha come from the
 * combo blobs (written in slot_prepare), so the variant leaves streams alone. */
#define OUTFIT_SLOT_VARIANTS {"red-top-chic-skirt", 0, 0, {K,K,K,K,C(128,128,128),C(128,128,0),C(128,0,0),C(255,0,0),K}}
#endif
#if OUTFIT_SLOT_EQUIP && !defined(OUTFIT_SLOT_VARIANTS)
/* Verified look (2026-12-11): stream set 1 = UNORM uv/15, w=1, surface lift 3,
 * strap z-stretch 2; neutral overlays; imported textures/alpha. */
#define OUTFIT_SLOT_VARIANTS {"red-top", 1, 0, {K,K,K,K,C(128,128,128),C(128,128,0),C(128,0,0),C(255,0,0),K}}
#endif
#ifndef OUTFIT_SLOT_VARIANTS
#define N4 C(128,128,128),C(128,128,0),C(128,0,0),C(255,0,0)
#define OUTFIT_SLOT_VARIANTS \
    {"realneck-gap0.3", 1, 0, {K,K,K,K,N4,K}}, \
    {"realneck-gap0.6", 2, 0, {K,K,K,K,N4,K}}, \
    {"realneck-gap1.0", 3, 0, {K,K,K,K,N4,K}}
#endif
static const struct slot_variant slot_variants[]={OUTFIT_SLOT_VARIANTS};
#undef K
#undef D
#undef C
#define SLOT_VARIANT_COUNT (sizeof(slot_variants)/sizeof(slot_variants[0]))
__attribute__((unused)) static size_t slot_variant_count(void) { return SLOT_VARIANT_COUNT; }
static const char *slot_variant_name(size_t v) { return slot_variants[v].name; }
struct slot_state {
    uint64_t records,source_records,fields[12],original[12],donor[9],current[12],tile_copy,tile_patched[2];
    uint32_t prototype[9][8];
    unsigned constants;
    struct { uint8_t slot,r,g,b,a; uint64_t srd; } made[SLOT_CONST_MAX];
};
static struct slot_state slot_state;
static uint64_t slot_positions;
extern const uint8_t slot_streams_blob_start[],slot_streams_blob_end[];
#define SLOT_STREAMS_OFFSET UINT64_C(0x1000)
#define SLOT_STREAMS_BYTES UINT64_C(0x12000)
/* wr() must not cross a page: larger unaligned copies corrupt the page tail. */
static int slot_wr(pid_t pid,uint64_t address,const void *data,size_t size) {
    const uint8_t *bytes=data;
    while (size) {
        size_t n=4096-(size_t)(address&4095);if (n>size) n=size;
        if (wr(pid,address,bytes,n)) return 1;
        address+=n;bytes+=n;size-=n;
    }
    return 0;
}
static int slot_rd(pid_t pid,uint64_t address,void *data,size_t size) {
    uint8_t *bytes=data;
    while (size) {
        size_t n=4096-(size_t)(address&4095);if (n>size) n=size;
        if (rd(pid,address,bytes,n)) return 1;
        address+=n;bytes+=n;size-=n;
    }
    return 0;
}
static void slot_dump_mapping(pid_t pid,uint64_t base_address) {
    static uint8_t buffer[0x10000];
    FILE *out=fopen("/data/yotei-outfit/mapping-head.bin","wb");if (!out) return;
    for (uint64_t off=0;off<0x10000*7;off+=sizeof(buffer)) {
        if (slot_rd(pid,base_address+off,buffer,sizeof(buffer))) memset(buffer,0xee,sizeof(buffer));
        fwrite(buffer,1,sizeof(buffer),out);
    }
    /* private material fixture page */
    if (slot_rd(pid,base_address+MATERIAL_FIXTURE_OFFSET,buffer,0x1000)) memset(buffer,0xee,0x1000);
    fwrite(buffer,1,0x1000,out);
    /* follow pointer-like words in the shader header (0x100) one level, 0x400 bytes each */
    static uint8_t header[0x100],block[0x400];memcpy(header,buffer,sizeof(header));
    for (unsigned o=0;o<0x100;o+=8) {
        uint64_t q;memcpy(&q,header+o,8);
        if (q<UINT64_C(0x8000000000) || q>=UINT64_C(0xc000000000)) continue;
        if (rd(pid,q,block,sizeof(block))) continue;
        uint64_t tag[2]={o,q};fwrite(tag,1,16,out);fwrite(block,1,sizeof(block),out);
    }
    fclose(out);puts("SLOT mapping head dumped");fflush(stdout);
}
extern const uint8_t slot_fixed_blob_start[],slot_fixed_blob_end[];
static uint8_t slot_streams_current;
static int slot_streams_set(pid_t pid,uint64_t pool_address,uint8_t set) {
    static uint8_t check[SLOT_STREAMS_BYTES];
    const size_t sets=(size_t)(slot_fixed_blob_end-slot_fixed_blob_start)/SLOT_STREAMS_BYTES;
    if (!set || set>sets) return 1;
    const uint8_t *data=slot_fixed_blob_start+(size_t)(set-1)*SLOT_STREAMS_BYTES;
    if (slot_wr(pid,pool_address+SLOT_STREAMS_OFFSET,data,SLOT_STREAMS_BYTES) ||
        slot_rd(pid,pool_address+SLOT_STREAMS_OFFSET,check,sizeof(check)) || memcmp(check,data,sizeof(check))) return 1;
    slot_streams_current=set;printf("SLOT fixed stream set %u written and verified\n",set);fflush(stdout);return 0;
}
static int slot_streams_canonical(pid_t pid,uint64_t pool_address) {
    static uint8_t check[SLOT_STREAMS_BYTES];
    if ((uint64_t)(slot_streams_blob_end-slot_streams_blob_start)!=SLOT_STREAMS_BYTES) return 1;
    if (slot_wr(pid,pool_address+SLOT_STREAMS_OFFSET,slot_streams_blob_start,SLOT_STREAMS_BYTES) ||
        slot_rd(pid,pool_address+SLOT_STREAMS_OFFSET,check,sizeof(check)) || memcmp(check,slot_streams_blob_start,sizeof(check))) return 1;
    slot_streams_current=0;puts("SLOT garment streams rewritten to the original upload bytes and verified");fflush(stdout);return 0;
}
#if OUTFIT_SLOT_COMBO
/* Combined garment: seven-attribute streams in the free 0x500000..0x600000
 * region (packet native-private-mesh-combo.bin points there), atlas textures
 * over the upload's five texture sections and the private alpha in place.
 * The upload's original texture bytes are not restored afterwards. */
extern const uint8_t slot_combo_streams_start[],slot_combo_streams_end[],slot_combo_textures_start[],slot_combo_textures_end[],
    slot_combo_alpha_start[],slot_combo_alpha_end[];
#define SLOT_COMBO_STREAMS_OFFSET UINT64_C(0x500000)
#define SLOT_COMBO_TEXTURES_OFFSET UINT64_C(0x13000)
#define SLOT_COMBO_TEXTURES_BYTES UINT64_C(0x402000)
static int slot_combo_part(pid_t pid,uint64_t address,const uint8_t *data,size_t size,const char *name) {
    static uint8_t check[0x10000];
    for (size_t off=0;off<size;off+=sizeof(check)) {
        const size_t n=size-off<sizeof(check)?size-off:sizeof(check);
        if (slot_wr(pid,address+off,data+off,n) || slot_rd(pid,address+off,check,n) || memcmp(check,data+off,n)) {
            printf("SLOT combo %s write/verify failed at +%#lx\n",name,(unsigned long)off);return 1; }
    }
    printf("SLOT combo %s: %#lx bytes at %#lx verified\n",name,(unsigned long)size,(unsigned long)address);fflush(stdout);return 0;
}
#ifndef OUTFIT_COMBO_EXTRA
#define OUTFIT_COMBO_EXTRA 0
#endif
/* Large outfits (OUTFIT_COMBO_EXTRA): streams at the start of the second block
 * (control-hook direct memory, see mesh_private_packet.h), the six physics
 * buffers at +2 MiB, 128 KiB each (16384 vertices). Otherwise the 8 MiB pool layout. */
#define SLOT_EXTRA_STREAMS_MAX UINT64_C(0x180000)
#define SLOT_EXTRA_PHYS UINT64_C(0x180000)
#define SLOT_EXTRA_PHYS_STRIDE UINT64_C(0x38000)   /* 28672 vertices; six buffers end at 0x2d0000 */
/* Pool-resident outfits (OUTFIT_COMBO_POOL): no donor arena. Streams start at
 * 0x500000 (0x48000 max, ending before the body-jiggle buffers); the physics
 * ring lives in the free tail 0x5b1000..0x600000 (25600 vertices at 8 B). */
#define SLOT_POOL_STREAMS_MAX UINT64_C(0x48000)
#define SLOT_POOL_PHYS_OFFSET UINT64_C(0x5b1000)
#define SLOT_POOL_PHYS_STRIDE UINT64_C(0xc800)
/* Split layout (OUTFIT_COMBO_SPLIT): static streams live in the private pool
 * (positions at 0x41a000, all remaining attributes at 0x500000); only the
 * physics ring stays in the donor arena. This outfit has no body-jiggle buffers. */
#define SLOT_SPLIT_POS_OFFSET UINT64_C(0x41a000)
#define SLOT_SPLIT_POS_BYTES UINT64_C(0x33700)
#define SLOT_SPLIT_POS_MAX UINT64_C(0x36000)
#define SLOT_SPLIT_REST_OFFSET UINT64_C(0x500000)
#define SLOT_SPLIT_REST_MAX (UINT64_C(0x600000)-SLOT_SPLIT_REST_OFFSET)
_Static_assert(SLOT_SPLIT_POS_OFFSET>=UINT64_C(0x41a000),"split positions follow upload metadata");
_Static_assert(SLOT_SPLIT_POS_OFFSET+SLOT_SPLIT_POS_BYTES<=UINT64_C(0x450000),"split positions precede alpha");
_Static_assert(SLOT_SPLIT_POS_BYTES<=SLOT_SPLIT_POS_MAX,"split positions fit their pool region");
_Static_assert(SLOT_SPLIT_REST_OFFSET+SLOT_SPLIT_REST_MAX<=UINT64_C(0x600000),"split attributes precede material fixture");
static uint64_t slot_streams_address(uint64_t pool_address) {
    if (OUTFIT_COMBO_SPLIT) return pool_address+SLOT_SPLIT_POS_OFFSET;
    return OUTFIT_COMBO_EXTRA ? mesh_private_extra_base : pool_address+SLOT_COMBO_STREAMS_OFFSET;
}
__attribute__((unused)) static int slot_combo_streams_early(pid_t pid) {
    const size_t streams=(size_t)(slot_combo_streams_end-slot_combo_streams_start);
    if (OUTFIT_COMBO_SPLIT) return 0;
    if (!OUTFIT_COMBO_EXTRA || !mesh_private_extra_base || !streams || streams>SLOT_EXTRA_STREAMS_MAX || !donor_guard_ok(pid)) return 1;
    return slot_combo_part(pid,mesh_private_extra_base,slot_combo_streams_start,streams,"streams (early, donor arena)");
}
static int slot_combo_write(pid_t pid,uint64_t pool_address) {
    const size_t streams=(size_t)(slot_combo_streams_end-slot_combo_streams_start);
    if (OUTFIT_COMBO_EXTRA && (!mesh_private_extra_base || mesh_private_extra_bytes<SLOT_EXTRA_PHYS+6*SLOT_EXTRA_PHYS_STRIDE)) {
        puts("SLOT combo: second block missing");return 1; }
    const uint64_t stream_limit=OUTFIT_COMBO_EXTRA?SLOT_EXTRA_STREAMS_MAX:OUTFIT_COMBO_POOL?SLOT_POOL_STREAMS_MAX:0x100000;
    const int split_bad=OUTFIT_COMBO_SPLIT && (streams<=SLOT_SPLIT_POS_BYTES || streams-SLOT_SPLIT_POS_BYTES>SLOT_SPLIT_REST_MAX);
    if (!streams || split_bad || (!OUTFIT_COMBO_SPLIT && streams>stream_limit) || (streams&4095) ||
        (uint64_t)(slot_combo_textures_end-slot_combo_textures_start)!=SLOT_COMBO_TEXTURES_BYTES ||
        (uint64_t)(slot_combo_alpha_end-slot_combo_alpha_start)!=PRIVATE_ALPHA_BYTES) { puts("SLOT combo blob sizes refused");return 1; }
    if (OUTFIT_COMBO_EXTRA && !donor_guard_ok(pid)) return 1;
    if (OUTFIT_COMBO_SPLIT)
        return slot_combo_part(pid,pool_address+SLOT_SPLIT_POS_OFFSET,slot_combo_streams_start,SLOT_SPLIT_POS_BYTES,"streams positions (private pool)") ||
               slot_combo_part(pid,pool_address+SLOT_SPLIT_REST_OFFSET,slot_combo_streams_start+SLOT_SPLIT_POS_BYTES,streams-SLOT_SPLIT_POS_BYTES,"streams attributes (private pool)") ||
               slot_combo_part(pid,pool_address+SLOT_COMBO_TEXTURES_OFFSET,slot_combo_textures_start,SLOT_COMBO_TEXTURES_BYTES,"atlas textures") ||
               slot_combo_part(pid,pool_address+PRIVATE_ALPHA_OFFSET,slot_combo_alpha_start,PRIVATE_ALPHA_BYTES,"atlas alpha");
    return slot_combo_part(pid,slot_streams_address(pool_address),slot_combo_streams_start,streams,"streams") ||
           slot_combo_part(pid,pool_address+SLOT_COMBO_TEXTURES_OFFSET,slot_combo_textures_start,SLOT_COMBO_TEXTURES_BYTES,"atlas textures") ||
           slot_combo_part(pid,pool_address+PRIVATE_ALPHA_OFFSET,slot_combo_alpha_start,PRIVATE_ALPHA_BYTES,"atlas alpha");
}
#if OUTFIT_COMBO_EXTRA && !OUTFIT_COMBO_SPLIT
static int slot_combo_streams_intact(pid_t pid) {
    const size_t size=(size_t)(slot_combo_streams_end-slot_combo_streams_start);
    if (!mesh_private_extra_base || !size) return 0;
    static uint8_t check[0x10000];
    for (size_t off=0;off<size;) {
        const size_t n=size-off>sizeof(check)?sizeof(check):size-off;
        if (kernel_proc_copyout(pid,(intptr_t)(mesh_private_extra_base+off),check,n) &&
            slot_rd(pid,mesh_private_extra_base+off,check,n)) return 0;
        if (memcmp(check,slot_combo_streams_start+off,n)) return 0;
        off+=n;
    }
    return 1;
}
#endif
#endif
#if OUTFIT_SLOT_COMBO && OUTFIT_SLOT_PHYSICS
/* Spring "physics" for the combined garment. Yotei does not simulate imported
 * meshes, so the equip loop reads the hero's per-joint world rows
 * (hero+0x268, 64-byte row-vector matrices, row = joint+1) and rewrites the
 * bind-space positions of our own vertex stream: one lagging 3D spring for the
 * skirt (plus hem flare from vertical motion) and one per cup on the chest. */
extern const uint8_t slot_combo_phys_start[],slot_combo_phys_end[];
struct slot_phys_spring { float p[3],v[3]; };
static struct {
    int ready; uint32_t n,top_count; float offset[3],scale,hips[9],chest[9],hips_bind[3],skirt_top;
    const uint8_t *verts; uint8_t *stream; size_t stream_bytes;
    struct slot_phys_spring skirt,cup[2]; float last_hips[3],last_chest[3]; int primed;
    uint64_t records[6]; unsigned next; int flip,body;
    uint32_t cup_lo,cup_hi,runs,run_lo[512],run_hi[512]; uint8_t filled[8];   /* moving-vertex range of the top; skirt = [top_count,n) */
} slot_phys;
#define SLOT_PHYS_BUFFERS_OFFSET UINT64_C(0x52c000)
#define SLOT_PHYS_BUFFER_STRIDE UINT64_C(0x9000)
/* Six-deep rings: physics writes run at ~60 Hz while cutscenes render at
 * ~30 fps, so a three-deep ring could rewrite a buffer an in-flight frame
 * still reads (black flicker). Buffers 3..5 live in the free 0x575000.. */
#define SLOT_RING 6u
_Static_assert(SLOT_POOL_PHYS_OFFSET+SLOT_RING*SLOT_POOL_PHYS_STRIDE<=UINT64_C(0x600000),"pool physics ring precedes material fixture");
_Static_assert((SLOT_POOL_PHYS_STRIDE&(UINT64_C(0x100)-1))==0,"pool physics buffers are 256-byte aligned");
_Static_assert(SLOT_COMBO_STREAMS_OFFSET+SLOT_POOL_STREAMS_MAX<=UINT64_C(0x548000),"pool streams precede body-jiggle buffers");
static uint64_t slot_phys_buffer(unsigned k) {
    return k<3 ? SLOT_PHYS_BUFFERS_OFFSET+(uint64_t)k*SLOT_PHYS_BUFFER_STRIDE : UINT64_C(0x575000)+(uint64_t)(k-3)*SLOT_PHYS_BUFFER_STRIDE;
}
static uint64_t slot_phys_stride(void) {
    return (OUTFIT_COMBO_EXTRA || OUTFIT_COMBO_SPLIT) ? SLOT_EXTRA_PHYS_STRIDE : OUTFIT_COMBO_POOL ? SLOT_POOL_PHYS_STRIDE : SLOT_PHYS_BUFFER_STRIDE;
}
static uint64_t slot_phys_address(uint64_t pool_address,unsigned k) {
    if (OUTFIT_COMBO_EXTRA || OUTFIT_COMBO_SPLIT) return mesh_private_extra_base+SLOT_EXTRA_PHYS+(uint64_t)k*SLOT_EXTRA_PHYS_STRIDE;
    if (OUTFIT_COMBO_POOL) return pool_address+SLOT_POOL_PHYS_OFFSET+(uint64_t)k*SLOT_POOL_PHYS_STRIDE;
    return pool_address+slot_phys_buffer(k);
}
static void slot_phys_records(const uint64_t records[6]) { memcpy(slot_phys.records,records,sizeof(slot_phys.records));slot_phys.flip=1; }
/* Point the six live LOD records' position attribute (+0xd0) and its fmt13
 * alias (+0xe8, +6), and their GPU descriptors (+0x180/+0x190 word0), at a
 * buffer. Each 4/8-byte store is single-word; the renderer copies the SRDs
 * per draw. */
static int slot_phys_point(pid_t pid,uint64_t address) {
    for (unsigned l=0;l<6;l++) {
        const uint64_t r=slot_phys.records[l],alias=address+6;const uint32_t lo=(uint32_t)address,alo=(uint32_t)alias;
        if (!r || wr(pid,r+0x180,&lo,4) || wr(pid,r+0x190,&alo,4) || wr(pid,r+0xd0,&address,8) || wr(pid,r+0xe8,&alias,8)) return 1;
    }
    return 0;
}
static int slot_phys_init(void) {
    const size_t bytes=(size_t)(slot_combo_phys_end-slot_combo_phys_start);
    if (bytes<120 || memcmp(slot_combo_phys_start,"YOPHYS02",8)) return 1;
    memcpy(&slot_phys.n,slot_combo_phys_start+8,4);
    if (!slot_phys.n || slot_phys.n>65535 || bytes!=12+16+72+16+(size_t)slot_phys.n*16) return 1;
    memcpy(slot_phys.offset,slot_combo_phys_start+12,12);memcpy(&slot_phys.scale,slot_combo_phys_start+24,4);
    memcpy(slot_phys.hips,slot_combo_phys_start+28,36);memcpy(slot_phys.chest,slot_combo_phys_start+64,36);
    memcpy(slot_phys.hips_bind,slot_combo_phys_start+100,12);memcpy(&slot_phys.top_count,slot_combo_phys_start+112,4);
    if (slot_phys.top_count>slot_phys.n) return 1;
    slot_phys.verts=slot_combo_phys_start+116;
    slot_phys.skirt_top=-1e9f;
    for (uint32_t v=slot_phys.top_count;v<slot_phys.n;v++) { float z;memcpy(&z,slot_phys.verts+(size_t)v*16+8,4);if (z>slot_phys.skirt_top) slot_phys.skirt_top=z; }slot_phys.stream_bytes=(size_t)slot_phys.n*8;
    if (slot_phys.stream_bytes>(size_t)(slot_combo_streams_end-slot_combo_streams_start) ||
        slot_phys.stream_bytes>(size_t)slot_phys_stride()) return 1;
    slot_phys.cup_lo=slot_phys.top_count;slot_phys.cup_hi=0;
    for (uint32_t v=0;v<slot_phys.top_count;v++) {
        const uint8_t *r=slot_phys.verts+(size_t)v*16+12;
        if (r[0]||r[1]||r[2]) { if (v<slot_phys.cup_lo) slot_phys.cup_lo=v; if (v+1>slot_phys.cup_hi) slot_phys.cup_hi=v+1; }
    }
    memset(slot_phys.filled,0,sizeof(slot_phys.filled));
    /* moving vertices as runs (gaps under 32 vertices merged); fall back to one range */
    slot_phys.runs=0;
    for (uint32_t v=slot_phys.cup_lo;v<slot_phys.cup_hi;v++) {
        const uint8_t *r=slot_phys.verts+(size_t)v*16+12;
        if (!(r[0]||r[1]||r[2])) continue;
        if (slot_phys.runs && v<=slot_phys.run_hi[slot_phys.runs-1]+32) slot_phys.run_hi[slot_phys.runs-1]=v+1;
        else if (slot_phys.runs<512) { slot_phys.run_lo[slot_phys.runs]=v; slot_phys.run_hi[slot_phys.runs]=v+1; slot_phys.runs++; }
        else { slot_phys.run_hi[511]=slot_phys.cup_hi; break; }
    }
    printf("PHYS moving vertices: top %u..%u (%u runs), skirt %u..%u of %u\n",(unsigned)slot_phys.cup_lo,(unsigned)slot_phys.cup_hi,(unsigned)slot_phys.runs,
        (unsigned)slot_phys.top_count,(unsigned)slot_phys.n,(unsigned)slot_phys.n);fflush(stdout);
    slot_phys.stream=malloc(slot_phys.stream_bytes);if (!slot_phys.stream) return 1;
    memcpy(slot_phys.stream,slot_combo_streams_start,slot_phys.stream_bytes);   /* positions are first */
    slot_phys.ready=1;slot_phys.primed=0;return 0;
}
static void slot_phys_step(struct slot_phys_spring *s,const float anchor[3],float k,float damping,float dt,float limit) {
    for (unsigned i=0;i<3;i++) {
        const float d=s->p[i]-anchor[i];
        s->v[i]+=(-k*d-damping*s->v[i])*dt;s->p[i]+=s->v[i]*dt;
    }
    float d[3],len=0;for (unsigned i=0;i<3;i++) { d[i]=s->p[i]-anchor[i];len+=d[i]*d[i]; }
    len=sqrtf(len);if (len>limit) for (unsigned i=0;i<3;i++) { s->p[i]=anchor[i]+d[i]/len*limit;s->v[i]*=0.5f; }
}
/* world offset -> joint local (rows) -> bind space (columns of bind rotation) */
static void slot_phys_to_bind(const float rows[16],const float bind[9],const float world[3],float out[3]) {
    float local[3];
    for (unsigned r=0;r<3;r++) {
        const float *axis=rows+r*4;const float len=sqrtf(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2])+1e-6f;
        local[r]=(world[0]*axis[0]+world[1]*axis[1]+world[2]*axis[2])/len;
    }
    for (unsigned i=0;i<3;i++) out[i]=bind[i*3]*local[0]+bind[i*3+1]*local[1]+bind[i*3+2]*local[2];
}
static void slot_phys_world_to_bind(const float hips_row[16],const float bind[9],const float hips_bind[3],const float world[3],float out[3]) {
    float d[3]={world[0]-hips_row[12],world[1]-hips_row[13],world[2]-hips_row[14]};
    slot_phys_to_bind(hips_row,bind,d,out);for (unsigned i=0;i<3;i++) out[i]+=hips_bind[i];
}
/* Push p out of a tapered capsule a->b (radius ra at a, rb at b). */
static void slot_phys_capsule(float p[3],const float a[3],const float b[3],float ra,float rb) {
    float ab[3],ap[3],len2=0,t=0;
    for (unsigned i=0;i<3;i++) { ab[i]=b[i]-a[i];ap[i]=p[i]-a[i];len2+=ab[i]*ab[i];t+=ap[i]*ab[i]; }
    t=len2>1e-6f?t/len2:0;if (t<0) t=0;if (t>1) t=1;
    float c[3],d[3],dist=0;for (unsigned i=0;i<3;i++) { c[i]=a[i]+ab[i]*t;d[i]=p[i]-c[i];dist+=d[i]*d[i]; }
    dist=sqrtf(dist);const float r=ra+(rb-ra)*t;
    if (dist<r && dist>1e-4f) for (unsigned i=0;i<3;i++) p[i]=c[i]+d[i]/dist*r;
}
static void slot_phys_reset(const float hips[3],const float chest[3]) {
    memset(&slot_phys.skirt,0,sizeof(slot_phys.skirt));memset(slot_phys.cup,0,sizeof(slot_phys.cup));
    memcpy(slot_phys.skirt.p,hips,12);memcpy(slot_phys.cup[0].p,chest,12);memcpy(slot_phys.cup[1].p,chest,12);
    memcpy(slot_phys.last_hips,hips,12);memcpy(slot_phys.last_chest,chest,12);slot_phys.primed=1;
}
static int slot_body_tick(pid_t pid,uint64_t pool_address,const float cup[2][3]);
static int slot_body_rest(pid_t pid);
static int slot_phys_tick(pid_t pid,uint64_t pool_address,uint64_t hero,float dt) {
    if (!slot_phys.ready) return 0;
    /* one direct read of the joint rows 2..107 per tick (the debugger read path
     * is slower and was issued up to seven times per tick) */
    static float rowbuf[106][16]; uint64_t rows=0;float hips_row[16],chest_row[16];
    if (rd(pid,hero+0x268,&rows,8) || !rows) return 1;
    if (kernel_proc_copyout(pid,(intptr_t)(rows+2*64),rowbuf,sizeof(rowbuf)) &&
        rd(pid,rows+2*64,rowbuf,sizeof(rowbuf))) return 1;
    memcpy(hips_row,rowbuf[0],64);memcpy(chest_row,rowbuf[6],64);
    const float *hips=hips_row+12,*chest=chest_row+12;
    /* Thigh capsules (joint 91/104 -> knee 92/105; world rows are joint+1),
     * expressed in hips bind space where the skirt vertices live. */
    float leg[2][2][3];int legs=(OUTFIT_PHYS_THIGH_R)>0.0f;   /* THIGH_R 0: skirt skinned to the legs instead */
    { const unsigned joints[2][2]={{91,92},{104,105}};
      for (unsigned l=0;l<2 && legs;l++) for (unsigned e=0;e<2;e++) {
          float row[16];if (joints[l][e]+1<2 || joints[l][e]+1>107) { legs=0;break; } memcpy(row,rowbuf[joints[l][e]+1-2],64);
          slot_phys_world_to_bind(hips_row,slot_phys.hips,slot_phys.hips_bind,row+12,leg[l][e]); } }
    float jump=0;for (unsigned i=0;i<3;i++) jump+=(hips[i]-slot_phys.last_hips[i])*(hips[i]-slot_phys.last_hips[i]);
    if (!slot_phys.primed || jump>60.0f*60.0f || !(dt>0) || dt>0.1f) slot_phys_reset(hips,chest);
    memcpy(slot_phys.last_hips,hips,12);memcpy(slot_phys.last_chest,chest,12);
    const int sub=4;
    for (int i=0;i<sub;i++) {
        slot_phys_step(&slot_phys.skirt,hips,OUTFIT_PHYS_SKIRT_K,OUTFIT_PHYS_SKIRT_DAMP,dt/sub,9.0f);
        slot_phys_step(&slot_phys.cup[0],chest,OUTFIT_PHYS_CUP_K,OUTFIT_PHYS_CUP_DAMP,dt/sub,OUTFIT_PHYS_CUP_LIMIT);
        slot_phys_step(&slot_phys.cup[1],chest,OUTFIT_PHYS_CUP_K*1.08f,OUTFIT_PHYS_CUP_DAMP,dt/sub,OUTFIT_PHYS_CUP_LIMIT);
    }
    float dw[3],skirt[3],cup[2][3];
    for (unsigned i=0;i<3;i++) dw[i]=slot_phys.skirt.p[i]-hips[i];
    slot_phys_to_bind(hips_row,slot_phys.hips,dw,skirt);
    const float lift=dw[2]>0?dw[2]:0;      /* skirt lifts/flares when the body drops faster than the hem */
    for (unsigned c=0;c<2;c++) {
        for (unsigned i=0;i<3;i++) dw[i]=(slot_phys.cup[c].p[i]-chest[i])*OUTFIT_PHYS_CUP_GAIN;
        slot_phys_to_bind(chest_row,slot_phys.chest,dw,cup[c]);
    }
    if (slot_phys.body && slot_body_tick(pid,pool_address,(const float (*)[3])cup)) { slot_phys.body=0;(void)slot_body_rest(pid);puts("BODY jiggle stopped");fflush(stdout); }
    /* Gravity: world down expressed in hips bind space. Standing upright it is
     * ~(0,0,-1); when the hips tilt, the hem is pulled back towards it. */
    float down[3];{ const float wdown[3]={0,0,-1};slot_phys_to_bind(hips_row,slot_phys.hips,wdown,down); }
    const float hang[3]={(down[0])*OUTFIT_PHYS_HANG,(down[1])*OUTFIT_PHYS_HANG,(down[2]+1.0f)*OUTFIT_PHYS_HANG};
    const float q=32767.0f/slot_phys.scale;
    for (uint32_t v=0;v<slot_phys.n;v++) {
        const uint8_t *rec=slot_phys.verts+(size_t)v*16;float p[3];memcpy(p,rec,12);
        const float ws=rec[12]/255.0f,wl=rec[13]/255.0f,wr=rec[14]/255.0f;
        const int skirt_vertex=v>=slot_phys.top_count;
        if (ws==0 && wl==0 && wr==0 && !skirt_vertex) continue;
        const float angle=rec[15]*(6.2831853f/255.0f),flare=ws*lift*OUTFIT_PHYS_FLARE,rx=cosf(angle),ry=sinf(angle);
        float o[3],c[3];
        for (unsigned i=0;i<3;i++) { o[i]=ws*skirt[i]*OUTFIT_PHYS_SKIRT_GAIN;c[i]=wl*cup[0][i]+wr*cup[1][i]; }
        if (skirt_vertex) {
            float len=slot_phys.skirt_top-p[2];if (len<0) len=0;
            const float t=len/40.0f;           /* 0 at the waistband */
            for (unsigned i=0;i<3;i++) o[i]+=hang[i]*len*t;
        }
        /* Skirt never swings in towards the legs: drop any inward radial part. */
        const float radial=o[0]*rx+o[1]*ry;if (radial<0) { o[0]-=radial*rx;o[1]-=radial*ry; }
        /* Cups never sink into the chest (bind +x is forward). */
        if (c[0]<0) c[0]=0;
        o[0]+=flare*rx;o[1]+=flare*ry;o[2]+=flare*0.3f;
        if (OUTFIT_PHYS_ZERO) { o[0]=o[1]=o[2]=c[0]=c[1]=c[2]=0; }
        p[0]+=o[0]+c[0];p[1]+=o[1]+c[1];p[2]+=o[2]+c[2];
        if (skirt_vertex && legs) for (unsigned l=0;l<2;l++)
            slot_phys_capsule(p,leg[l][0],leg[l][1],OUTFIT_PHYS_THIGH_R+OUTFIT_PHYS_LEG_MARGIN,OUTFIT_PHYS_KNEE_R+OUTFIT_PHYS_LEG_MARGIN);
        int16_t out[3];
        for (unsigned i=0;i<3;i++) { float x=(p[i]-slot_phys.offset[i])*q;if (x>32767) x=32767;if (x<-32767) x=-32767;out[i]=(int16_t)lrintf(x); }
        memcpy(slot_phys.stream+(size_t)v*8,out,6);
    }
    if (OUTFIT_COMBO_EXTRA && !donor_guard_ok(pid)) return 1;
    if (!slot_phys.flip) return slot_wr(pid,slot_streams_address(pool_address),slot_phys.stream,slot_phys.stream_bytes);
    /* Triple buffering: fill a buffer no in-flight frame uses, then flip.
     * Split-pool outfits rewrite the whole stream every tick: only the ring
     * buffers are borrowed from the game, so any in-place native re-stream is
     * repaired before the next draw instead of leaving stale static vertices. */
    const uint64_t buffer=slot_phys_address(pool_address,slot_phys.next);
    if (OUTFIT_COMBO_SPLIT || !slot_phys.filled[slot_phys.next]) {
        if (slot_wr(pid,buffer,slot_phys.stream,slot_phys.stream_bytes)) return 1;
        slot_phys.filled[slot_phys.next]=1;
    } else {
        /* static vertices are already in this buffer: rewrite only the moving ranges */
        for (uint32_t k=0;k<slot_phys.runs;k++) {
            const uint32_t lo=slot_phys.run_lo[k],hi=slot_phys.run_hi[k];
            if (slot_wr(pid,buffer+(uint64_t)lo*8,slot_phys.stream+(size_t)lo*8,(size_t)(hi-lo)*8)) return 1;
        }
        if (slot_phys.n>slot_phys.top_count &&
            slot_wr(pid,buffer+(uint64_t)slot_phys.top_count*8,slot_phys.stream+(size_t)slot_phys.top_count*8,(size_t)(slot_phys.n-slot_phys.top_count)*8)) return 1;
    }
    if (slot_phys_point(pid,buffer)) return 1;
    slot_phys.next=(slot_phys.next+1)%SLOT_RING;return 0;
}
/* ---- Body (torso mesh) jiggle --------------------------------------------
 * The game's six torso LOD meshes (source meshes 192..197) get the same cup
 * springs. Each tick re-reads the game's own position stream (so the watcher's
 * chest presets still apply), offsets the breast region, writes one of three
 * buffers in our pool and points the LOD's position descriptors (+0x68 table,
 * attributes 0 and 1) at it. Only the low address word changes after the
 * first switch, which is done with the title paused (torso.lock). */
#define SLOT_BODY_BUFFERS_OFFSET UINT64_C(0x548000)
#define SLOT_BODY_SET_STRIDE UINT64_C(0xb000)
static uint64_t slot_body_set(unsigned k) {
    return k<3 ? SLOT_BODY_BUFFERS_OFFSET+(uint64_t)k*SLOT_BODY_SET_STRIDE : UINT64_C(0x590000)+(uint64_t)(k-3)*SLOT_BODY_SET_STRIDE;
}
#define SLOT_BODY_FRAMES_OFFSET UINT64_C(0x56a000)
extern const uint8_t slot_torso_size2_start[],slot_torso_size2_end[];
static struct {
    int active; unsigned next;
    uint64_t srds[6],stream[6],buffer_off[6]; uint32_t count[6],original[6][16];
    const uint8_t *size2_pos[6],*size2_frames[6],*size0_pos[6];
    float offset[6][3],scale[6]; uint8_t *weights[6][2]; uint8_t *raw;
} slot_body;
static int slot_body_pause(pid_t pid,int stop,int *lock) {
    if (stop) {
        *lock=open("/data/yotei-outfit/torso.lock",O_CREAT|O_RDWR,0666);if (*lock<0) return 1;
        if (({int _r=1;for(int _i=0;_i<60 && (_r=flock(*lock,LOCK_EX|LOCK_NB));_i++) usleep(50000);_r;})) { close(*lock);*lock=-1;return 1; }
        if (kill(pid,SIGSTOP)) { close(*lock);*lock=-1;return 1; }
        uint64_t sec,usec;int status=0;
        for (unsigned i=0;i<50 && status!=4;i++) { if (torso_identity(pid,&sec,&usec,&status)) break;if (status!=4) usleep(10000); }
        if (status!=4) { kill(pid,SIGCONT);close(*lock);*lock=-1;return 1; }
        return 0;
    }
    kill(pid,SIGCONT);if (*lock>=0) close(*lock);*lock=-1;return 0;
}
static int slot_body_point(pid_t pid,uint64_t pool_address,unsigned set,int full) {
    for (unsigned l=0;l<6;l++) {
        const uint64_t addr=pool_address+slot_body_set(set)+slot_body.buffer_off[l];
        for (unsigned a=0;a<2;a++) {
            const uint64_t ptr=addr+(a?6u:0u);
            if (full) { uint32_t w[2]={(uint32_t)ptr,(slot_body.original[l][a*4+1]&0xffff0000u)|(uint32_t)(ptr>>32)};
                        if (wr(pid,slot_body.srds[l]+a*16,w,8)) return 1; }
            else { const uint32_t lo=(uint32_t)ptr;if (wr(pid,slot_body.srds[l]+a*16,&lo,4)) return 1; }
        }
    }
    return 0;
}
static int slot_body_init(pid_t pid,uint64_t base) {
    struct outfit_control st={0};uint64_t array=0;
    if (!OUTFIT_PHYS_BODY || model_configure(pid,base,&st,0) || rd(pid,st.model_source+0xc0,&array,8)) return 1;
    uint64_t cursor=0;size_t max_bytes=0;
    for (unsigned l=0;l<6;l++) {
        uint64_t mesh=0,attrs=0;struct { uint64_t p; uint32_t f,g,s,c; } a0,a1;float off[4];
        if (rd(pid,array+(uint64_t)(192+l)*8,&mesh,8) || rd(pid,mesh+0x60,&attrs,8) || rd(pid,mesh+0x68,&slot_body.srds[l],8) ||
            rd(pid,attrs,&a0,24) || rd(pid,attrs+24,&a1,24) || rd(pid,mesh+0x38,off,16) ||
            a0.f!=66 || a0.s!=8 || a1.f!=13 || a1.p!=a0.p+6 || !a0.c || a0.c>8192 ||
            rd(pid,slot_body.srds[l],slot_body.original[l],64) || slot_body.original[l][0]!=(uint32_t)a0.p) return 1;
        slot_body.stream[l]=a0.p;slot_body.count[l]=a0.c;memcpy(slot_body.offset[l],off,12);slot_body.scale[l]=off[3];
        slot_body.buffer_off[l]=cursor;cursor+=((uint64_t)a0.c*8+255)&~UINT64_C(255);
        if ((size_t)a0.c*8>max_bytes) max_bytes=(size_t)a0.c*8;
    }
    if (cursor>SLOT_BODY_SET_STRIDE) return 1;
    /* Size-2 chest shape/frames come from the watcher's own package; the game's
     * streams stay at size 0 (CPU-side readers of those streams produced the
     * back-texture artefact when the chest was patched in place). */
    { const uint8_t *pk=slot_torso_size2_start;const size_t pkb=(size_t)(slot_torso_size2_end-slot_torso_size2_start);
      uint32_t hdr[5];if (pkb<24 || memcmp(pk,"YOTOR01",7)) return 1;memcpy(hdr,pk+8,16);
      size_t o=24;
      for (uint32_t r=0;r<hdr[2];r++) {
          uint32_t rec[6];if (o+48>pkb) return 1;memcpy(rec,pk+o,24);o+=48;
          const uint32_t lod=rec[0],kind=rec[1],size=rec[4];if (o+2*(size_t)size>pkb || lod>=6) return 1;
          if (kind==1 && size==slot_body.count[lod]*8) { slot_body.size0_pos[lod]=pk+o;slot_body.size2_pos[lod]=pk+o+size; }
          if (kind==2 && size==slot_body.count[lod]*8) slot_body.size2_frames[lod]=pk+o+size;
          o+=2*(size_t)size;
      }
      for (unsigned l=0;l<6;l++) if (!slot_body.size2_pos[l] || !slot_body.size2_frames[l]) return 1; }
    slot_body.raw=malloc(max_bytes);if (!slot_body.raw) return 1;
    /* Breast weights from LOD0's live shape: tips are the most forward points
     * per side in the chest band; Gaussian falloff, front only, none above 143. */
    float tip[2][3]={{0}};
    for (unsigned l=0;l<6;l++) {
        const size_t bytes=(size_t)slot_body.count[l]*8;
        memcpy(slot_body.raw,slot_body.size2_pos[l],bytes);
        for (unsigned side=0;side<2;side++) { slot_body.weights[l][side]=calloc(slot_body.count[l],1);if (!slot_body.weights[l][side]) return 1; }
        if (!l) for (uint32_t v=0;v<slot_body.count[0];v++) {
            int16_t q[3];memcpy(q,slot_body.raw+(size_t)v*8,6);float p[3];
            for (unsigned i=0;i<3;i++) { float x=q[i]/32767.0f;if (x<-1) x=-1;p[i]=x*slot_body.scale[0]+slot_body.offset[0][i]; }
            if (p[2]<122 || p[2]>142) continue;
            const unsigned side=p[1]>2?0:(p[1]<-2?1:2);if (side>1) continue;
            if (p[0]>tip[side][0]) memcpy(tip[side],p,12);
        }
        for (uint32_t v=0;v<slot_body.count[l];v++) {
            int16_t q[3];memcpy(q,slot_body.raw+(size_t)v*8,6);float p[3];
            for (unsigned i=0;i<3;i++) { float x=q[i]/32767.0f;if (x<-1) x=-1;p[i]=x*slot_body.scale[l]+slot_body.offset[l][i]; }
            for (unsigned side=0;side<2;side++) {
                const float dy=p[1]-tip[side][1],dz=p[2]-tip[side][2];
                float w=expf(-(dy*dy+dz*dz)/(2*5.5f*5.5f));
                float front=(p[0]-(tip[side][0]-9))/6;front=front<0?0:(front>1?1:front);
                float neck=(143-p[2])/3;neck=neck<0?0:(neck>1?1:neck);
                slot_body.weights[l][side][v]=(uint8_t)lrintf(w*front*neck*255);
            }
        }
    }
    printf("BODY jiggle tips L(%.1f %.1f %.1f) R(%.1f %.1f %.1f)\n",tip[0][0],tip[0][1],tip[0][2],tip[1][0],tip[1][1],tip[1][2]);
    return 0;
}
static int slot_body_tick(pid_t pid,uint64_t pool_address,const float cup[2][3]) {
    const unsigned set=slot_body.next;
    for (unsigned l=0;l<6;l++) {
        uint32_t check=0;
        if (slot_body.active && (rd(pid,slot_body.srds[l]+4,&check,4) || (check&0xffff)!=(uint32_t)(pool_address>>32))) return 1;
        const size_t bytes=(size_t)slot_body.count[l]*8;
        memcpy(slot_body.raw,slot_body.size2_pos[l],bytes);
        const float q=32767.0f/slot_body.scale[l];
        for (uint32_t v=0;v<slot_body.count[l];v++) {
            const float wl=slot_body.weights[l][0][v]/255.0f,wr=slot_body.weights[l][1][v]/255.0f;
            if (wl==0 && wr==0) continue;
            int16_t qv[3];memcpy(qv,slot_body.raw+(size_t)v*8,6);
            float o[3];for (unsigned i=0;i<3;i++) o[i]=wl*cup[0][i]+wr*cup[1][i];
            if (o[0]<0) o[0]=0;
            for (unsigned i=0;i<3;i++) { float x=qv[i]+o[i]*q;if (x>32767) x=32767;if (x<-32767) x=-32767;qv[i]=(int16_t)lrintf(x); }
            memcpy(slot_body.raw+(size_t)v*8,qv,6);
        }
        if (slot_wr(pid,pool_address+slot_body_set(set)+slot_body.buffer_off[l],slot_body.raw,bytes)) return 1;
    }
    if (!slot_body.active) {
        for (unsigned l=0;l<6;l++)
            if (slot_wr(pid,pool_address+SLOT_BODY_FRAMES_OFFSET+slot_body.buffer_off[l],slot_body.size2_frames[l],(size_t)slot_body.count[l]*8)) return 1;
        int lock=-1;if (slot_body_pause(pid,1,&lock)) return 0;     /* try again next tick */
        int failed=slot_body_point(pid,pool_address,set,1);
        for (unsigned l=0;l<6 && !failed;l++) for (unsigned a=2;a<4;a++) {
            const uint64_t ptr=pool_address+SLOT_BODY_FRAMES_OFFSET+slot_body.buffer_off[l]+(a==3?4u:0u);
            uint32_t w[2]={(uint32_t)ptr,(slot_body.original[l][a*4+1]&0xffff0000u)|(uint32_t)(ptr>>32)};
            failed|=wr(pid,slot_body.srds[l]+a*16,w,8)!=0;
        }
        slot_body_pause(pid,0,&lock);if (failed) return 1;
        slot_body.active=1;puts("BODY jiggle descriptors switched to private buffers");fflush(stdout);
    } else if (slot_body_point(pid,pool_address,set,0)) return 1;
    slot_body.next=(set+1)%SLOT_RING;return 0;
}
static int slot_body_rest(pid_t pid) {
    if (!slot_body.active) return 0;
    int lock=-1;if (slot_body_pause(pid,1,&lock)) return 1;
    int failed=0;for (unsigned l=0;l<6;l++) failed|=wr(pid,slot_body.srds[l],slot_body.original[l],64)!=0;
    slot_body_pause(pid,0,&lock);
    if (!failed) { slot_body.active=0;puts("BODY jiggle descriptors restored to the game's streams");fflush(stdout); }
    return failed;
}
static int slot_phys_tick_current(pid_t pid,uint64_t hero,float dt) { return slot_phys_tick(pid,slot_positions-UINT64_C(0x1000),hero,dt); }
static int slot_phys_rest(pid_t pid,uint64_t pool_address) {
    if (!slot_phys.ready) return 0;
    if (OUTFIT_COMBO_EXTRA && !donor_guard_ok(pid)) return 1;
    if (slot_phys.flip && slot_phys_point(pid,slot_streams_address(pool_address))) return 1;
    return slot_wr(pid,slot_streams_address(pool_address),slot_combo_streams_start,slot_phys.stream_bytes);
}
static void slot_phys_records_set(const uint64_t r[6]) { slot_phys_records(r); }
static void slot_phys_body_start(pid_t pid,uint64_t base) {
    slot_phys.body=!slot_body_init(pid,base);
    printf("BODY jiggle %s\n",slot_phys.body?"enabled":"unavailable");fflush(stdout);
}
static int slot_phys_rest_current(pid_t pid) {
    if (slot_phys.body) (void)slot_body_rest(pid); return slot_phys_rest(pid,slot_positions-UINT64_C(0x1000)); }
#endif
#define SLOT_POSITIONS_OFFSET UINT64_C(0x1000)
#define SLOT_VERTICES 1659u
static void slot_bc4(uint8_t out[8],uint8_t v) { memset(out,0,8);out[0]=v;out[1]=v; }
static uint16_t slot_565(uint8_t r,uint8_t g,uint8_t b) {
    return (uint16_t)(((r*31+127)/255)<<11|((g*63+127)/255)<<5|((b*31+127)/255));
}
/* Build a 1x1 texel block for the slot's native format. Returns block size. */
static size_t slot_block(uint8_t out[16],unsigned format,uint8_t r,uint8_t g,uint8_t b,uint8_t a) {
    memset(out,0,16);
    if (format==169) { const uint16_t c=slot_565(r,g,b);memcpy(out,&c,2);memcpy(out+2,&c,2);return 8; }
    if (format==175) { slot_bc4(out,r);return 8; }
    if (format==177) { slot_bc4(out,r);slot_bc4(out+8,g);return 16; }
    if (format==173) { slot_bc4(out,a);const uint16_t c=slot_565(r,g,b);memcpy(out+8,&c,2);memcpy(out+10,&c,2);return 16; }
    return 0;
}
static int slot_descriptor(uint32_t out[8],const uint32_t in[8],uint64_t address) {
    memcpy(out,in,32);
    const unsigned format=(in[1]>>20)&511;
    if (!address || address>>48 || address&255 || (in[3]>>28)!=9 || ((in[3]>>20)&31)!=5 || (in[6]&(1u<<21)) ||
        (format!=169 && format!=175 && format!=177 && format!=173)) return 1;
    out[0]=(uint32_t)(address>>8);out[1]=(in[1]&~0xc00000ffu)|(uint32_t)(address>>40);
    out[2]=in[2]&0xf0000000u;out[3]=in[3]&~0xff000u;out[5]=in[5]&~0xf0u;
    return 0;
}
static int slot_pointer(pid_t pid,const struct resource_trace_session *session,const uint64_t want[12]) {
    int result=1,paused=0,uncertain=0,status=0;uint64_t sec,usec;
    const int lock=open("/data/yotei-outfit/torso.lock",O_CREAT|O_RDWR,0666);if (lock<0) return 1;
    if (({int _r=1;for(int _i=0;_i<60 && (_r=flock(lock,LOCK_EX|LOCK_NB));_i++) usleep(50000);_r;})) { close(lock);return 1; }
    if (resource_trace_identity(pid,session) || kill(pid,SIGSTOP)) goto done;
    paused=1;alarm(3);
    for (unsigned i=0;i<50;i++) {
        if (resource_trace_identity(pid,session) || torso_identity(pid,&sec,&usec,&status) || torso_alarm) goto done;
        if (status==4) break;usleep(10000);
    }
    if (status!=4) goto done;
    struct torso_span spans[12];unsigned n=0;uint8_t scratch[8];
    for (unsigned s=0;s<12;s++) {
        if (want[s]==slot_state.current[s]) continue;
        spans[n++]=(struct torso_span){slot_state.fields[s],8,(const uint8_t *)&slot_state.current[s],(const uint8_t *)&want[s]};
    }
    if (n) {
        const int rc=torso_transfer(spans,n,0,torso_io_read,torso_io_write,&pid,scratch,sizeof(scratch));
        if (rc) { uncertain=rc==3;goto done; }
    }
    for (unsigned s=0;s<12;s++) slot_state.current[s]=want[s];
    result=0;
done:
    alarm(0);
    if (paused && !uncertain && !resource_trace_identity(pid,session)) (void)kill(pid,SIGCONT);
    if (uncertain) { mesh_geometry_stopped=1;puts("SLOT pointer rollback uncertain; title left stopped"); }
    close(lock);return result;
}
__attribute__((unused)) static void slot_dump_donor(pid_t pid,const struct actor_binding_state *actor) {
    struct actor_binding_saved saved[6];
    FILE *out=fopen("/data/yotei-outfit/donor-streams.bin","wb");if (!out) return;
    if (rd(pid,actor->saved,saved,sizeof(saved))) { fclose(out);return; }
    static uint8_t buffer[65536];
    for (unsigned i=0;i<6;i++) {
        uint8_t header[0xd0];uint64_t mesh=saved[i].words[0];
        if (rd(pid,mesh,header,sizeof(header))) continue;
        uint32_t tag[4]={0x4d455348u,i,(uint32_t)sizeof(header),0};fwrite(tag,1,16,out);fwrite(&mesh,1,8,out);fwrite(header,1,sizeof(header),out);
        uint64_t attributes;uint16_t count;memcpy(&attributes,header+0x60,8);memcpy(&count,header+0x70,2);
        if (count>12) count=12;
        for (unsigned a=0;a<count;a++) {
            uint8_t row[24];if (rd(pid,attributes+(uint64_t)a*24,row,24)) break;
            uint64_t stream;uint32_t fmt,gfmt,stride,vertices;memcpy(&stream,row,8);memcpy(&fmt,row+8,4);memcpy(&gfmt,row+12,4);memcpy(&stride,row+16,4);memcpy(&vertices,row+20,4);
            size_t bytes=(size_t)stride*vertices;if (bytes>sizeof(buffer)) bytes=sizeof(buffer);
            const int ok=bytes && !rd(pid,stream,buffer,bytes);
            uint32_t atag[4]={0x41545452u,a,ok?(uint32_t)bytes:0,0};fwrite(atag,1,16,out);fwrite(row,1,24,out);
            if (ok) fwrite(buffer,1,bytes,out);
            printf("SLOT donor lod%u attr%u fmt%u stride%u count%u stream=%#lx %s\n",i,a,fmt,stride,vertices,(unsigned long)stream,ok?"dumped":"unreadable");
        }
    }
    fclose(out);fflush(stdout);
}
static int slot_prepare(pid_t pid,const struct resource_trace_session *session,
                        const struct resource_pool_memory *pool,const struct actor_binding_state *actor) {
    if (OUTFIT_SLOT_DUMP_ONLY) { slot_dump_mapping(pid,pool->address);return 1; }
    if (slot_streams_canonical(pid,pool->address)) return 1;
#if OUTFIT_SLOT_COMBO
    if (slot_combo_write(pid,pool->address)) return 1;
#endif
    memset(&slot_state,0,sizeof(slot_state));slot_positions=pool->address+SLOT_POSITIONS_OFFSET;
    if (!garment_upload_owned(pid,session,pool->address) || !actor->bound ||
        actor->private_shader!=pool->address+MATERIAL_FIXTURE_OFFSET ||
        rd(pid,actor->private_shader+0x30,&slot_state.records,8) || slot_state.records!=actor->private_shader+0x100 ||
        rd(pid,actor->source_shader+0x30,&slot_state.source_records,8)) return 1;
    for (unsigned s=0;s<9;s++) {
        slot_state.fields[s]=slot_state.records+(uint64_t)s*32+8;
        if (rd(pid,slot_state.fields[s],&slot_state.original[s],8) ||
            rd(pid,slot_state.source_records+(uint64_t)s*32+8,&slot_state.donor[s],8) ||
            !slot_state.original[s] || !slot_state.donor[s] ||
            rd(pid,s<3?slot_state.original[s]:slot_state.donor[s],slot_state.prototype[s],32)) return 1;
        slot_state.current[s]=slot_state.original[s];
    }
    /* Private copy of the material constant block with an identity g_texmaterial UV transform. */
    {
        static float block[0x420/4],check[0x420/4];
        slot_state.fields[9]=actor->private_shader+0x50;slot_state.tile_copy=actor->private_shader+0xb00;
        if (rd(pid,slot_state.fields[9],&slot_state.original[9],8) || !slot_state.original[9] ||
            slot_rd(pid,slot_state.original[9],block,sizeof(block)) || block[0]!=15.0f || block[3]!=15.0f) {
            puts("SLOT material constant block not as expected; refusing");return 1;
        }
        slot_state.current[9]=slot_state.original[9];
        slot_state.fields[10]=slot_state.original[9];slot_state.fields[11]=slot_state.original[9]+8;
        memcpy(&slot_state.original[10],block,8);memcpy(&slot_state.original[11],block+2,8);
        slot_state.current[10]=slot_state.original[10];slot_state.current[11]=slot_state.original[11];
        const float identity[4]={1.0f,0.0f,0.0f,1.0f};
        memcpy(&slot_state.tile_patched[0],identity,8);memcpy(&slot_state.tile_patched[1],identity+2,8);
        block[0]=1.0f;block[1]=0.0f;block[2]=0.0f;block[3]=1.0f;
        if (slot_wr(pid,slot_state.tile_copy,block,sizeof(block)) || slot_rd(pid,slot_state.tile_copy,check,sizeof(check)) ||
            memcmp(block,check,sizeof(block))) return 1;
        printf("SLOT private material constants at %#lx (uv transform 15 -> 1)\n",(unsigned long)slot_state.tile_copy);
    }
    for (size_t v=0;v<SLOT_VARIANT_COUNT;v++) for (unsigned s=0;s<9;s++) {
        const struct slot_choice *c=&slot_variants[v].slot[s];
        if (c->kind!=SLOT_CONST) continue;
        unsigned m=0;
        for (;m<slot_state.constants;m++) if (slot_state.made[m].slot==s && slot_state.made[m].r==c->r &&
            slot_state.made[m].g==c->g && slot_state.made[m].b==c->b && slot_state.made[m].a==c->a) break;
        if (m<slot_state.constants) continue;
        if (m>=SLOT_CONST_MAX) return 1;
        uint8_t block[16],page[4096],check[4096];uint32_t srd[8],again[8];
        const size_t size=slot_block(block,(slot_state.prototype[s][1]>>20)&511,c->r,c->g,c->b,c->a);
        if (!size) return 1;
        for (size_t o=0;o<sizeof(page);o+=size) memcpy(page+o,block,size);
        const uint64_t texel=pool->address+SLOT_CONST_OFFSET+(uint64_t)m*0x1000,srd_address=pool->address+SLOT_SRD_OFFSET+(uint64_t)m*32;
        if (slot_descriptor(srd,slot_state.prototype[s],texel)) return 1;
        /* Only claim pages that are empty or already hold this experiment's block pattern. */
        if (rd(pid,texel,check,sizeof(check))) return 1;
        int empty=1,repeating=1;
        for (size_t o=0;o<sizeof(check);o++) { if (check[o]) empty=0; if (check[o]!=check[o%16]) repeating=0; }
        if (!empty && !repeating) { printf("SLOT constant page %#lx in use; refusing\n",(unsigned long)texel);return 1; }
        if (wr(pid,texel,page,sizeof(page)) || rd(pid,texel,check,sizeof(check)) || memcmp(check,page,sizeof(page)) ||
            wr(pid,srd_address,srd,32) || rd(pid,srd_address,again,32) || memcmp(again,srd,32)) return 1;
        slot_state.made[m].slot=(uint8_t)s;slot_state.made[m].r=c->r;slot_state.made[m].g=c->g;
        slot_state.made[m].b=c->b;slot_state.made[m].a=c->a;slot_state.made[m].srd=srd_address;slot_state.constants++;
        printf("SLOT constant slot%u fmt%u rgba=%u,%u,%u,%u texel=%#lx srd=%#lx\n",s,(slot_state.prototype[s][1]>>20)&511,
            c->r,c->g,c->b,c->a,(unsigned long)texel,(unsigned long)srd_address);
    }
    fflush(stdout);return 0;
}
static int slot_apply(pid_t pid,const struct resource_trace_session *session,size_t v) {
    uint64_t want[12];
    want[9]=slot_variants[v].tile1==1?slot_state.tile_copy:slot_state.original[9];
    want[10]=slot_variants[v].tile1==2?slot_state.tile_patched[0]:slot_state.original[10];
    want[11]=slot_variants[v].tile1==2?slot_state.tile_patched[1]:slot_state.original[11];
    for (unsigned s=0;s<9;s++) {
        const struct slot_choice *c=&slot_variants[v].slot[s];want[s]=slot_state.original[s];
        if (c->kind==SLOT_DONOR) want[s]=slot_state.donor[s];
        else if (c->kind==SLOT_CONST) {
            for (unsigned m=0;m<slot_state.constants;m++) if (slot_state.made[m].slot==s && slot_state.made[m].r==c->r &&
                slot_state.made[m].g==c->g && slot_state.made[m].b==c->b && slot_state.made[m].a==c->a) want[s]=slot_state.made[m].srd;
            if (want[s]==slot_state.original[s]) return 1;
        }
    }
    if (slot_variants[v].streams && slot_variants[v].streams!=slot_streams_current && slot_streams_set(pid,slot_positions-SLOT_POSITIONS_OFFSET,slot_variants[v].streams)) return 1;
    return slot_pointer(pid,session,want);
}
static int slot_restore(pid_t pid,const struct resource_trace_session *session) {
    if (resource_trace_identity(pid,session)) return 1;
#if OUTFIT_SLOT_COMBO
    { /* The private-alpha loader requires its own immutable bytes on the next run. */
      extern const uint8_t private_alpha_blob_start[];
      if (slot_combo_part(pid,slot_positions-SLOT_POSITIONS_OFFSET+PRIVATE_ALPHA_OFFSET,private_alpha_blob_start,PRIVATE_ALPHA_BYTES,"original alpha")) return 1; }
#endif
    if (slot_streams_canonical(pid,slot_positions-SLOT_POSITIONS_OFFSET)) return 1;
    return slot_pointer(pid,session,slot_state.original);
}
#endif

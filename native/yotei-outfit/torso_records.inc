/* Mode 48: read-only dump of the torso LOD mesh records (source meshes 192..197):
 * attribute table (+0x60), descriptor table (+0x68) and the position SRDs. */
static int torso_records_main(pid_t pid,uint64_t base) {
    struct outfit_control state={0};uint64_t array=0;
    if (model_configure(pid,base,&state,0) || rd(pid,state.model_source+0xc0,&array,8)) return 1;
    for (unsigned lod=0;lod<6;lod++) {
        uint64_t mesh=0,attrs=0,srds=0;uint16_t n=0;float bounds[6],off[4];
        if (rd(pid,array+(uint64_t)(192+lod)*8,&mesh,8) || rd(pid,mesh+0x60,&attrs,8) || rd(pid,mesh+0x68,&srds,8) ||
            rd(pid,mesh+0x70,&n,2) || rd(pid,mesh+0x20,bounds,24) || rd(pid,mesh+0x38,off,16)) return 1;
        printf("LOD%u mesh=%#lx attrs=%#lx srds=%#lx n=%u off(%.3f %.3f %.3f) scale %.3f\n",lod,(unsigned long)mesh,(unsigned long)attrs,(unsigned long)srds,n,off[0],off[1],off[2],off[3]);
        for (unsigned a=0;a<n && a<10;a++) {
            struct { uint64_t p; uint32_t f,g,s,c; } at;uint32_t w[4]={0};
            rd(pid,attrs+a*24,&at,24);if (srds) rd(pid,srds+a*16,w,16);
            printf("  a%u ptr=%#lx fmt=%u stride=%u count=%u | srd %08x %08x %08x %08x\n",a,(unsigned long)at.p,at.f,at.s,at.c,w[0],w[1],w[2],w[3]);
        }
    }
    return 0;
}

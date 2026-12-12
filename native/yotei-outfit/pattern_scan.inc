/* Mode 44: read-only scan of CPU heap regions for joint 8's reference local
 * translation (three exact floats) to find per-instance rest/local pose copies. */
static int pattern_scan_main(pid_t pid,uint64_t base) {
    (void)base;
    const float needle_f[3]={1.96f,-10.01f,-15.88f};uint8_t needle[12];memcpy(needle,needle_f,12);
    int mib[4]={CTL_KERN,KERN_PROC,KERN_PROC_VMMAP,(int)pid};size_t size=0;
    if (sysctl(mib,4,NULL,&size,NULL,0) || !size) return 1;
    size+=size/4;uint8_t *map=malloc(size);if (!map || sysctl(mib,4,map,&size,NULL,0)) return 1;
    static uint8_t buf[0x100000+16];unsigned hits=0;uint64_t scanned=0;
    for (size_t off=0;off+sizeof(int)<=size;) {
        int es;memcpy(&es,map+off,4);if (es<(int)(offsetof(struct kinfo_vmentry,kve_protection)+4) || (size_t)es>size-off) break;
        struct kinfo_vmentry e={0};memcpy(&e,map+off,(size_t)es<sizeof(e)?(size_t)es:sizeof(e));off+=(size_t)es;
        const uint64_t s=e.kve_start,t=e.kve_end;
        if (!(e.kve_protection&1) || (e.kve_protection&4)) continue;
        if (!((s>=UINT64_C(0x1000000000) && t<=UINT64_C(0x1100000000)) || (s>=UINT64_C(0x8000000000) && t<=UINT64_C(0x9000000000)))) continue;
        if (t-s>(UINT64_C(4)<<30)) continue;
        for (uint64_t a=s;a<t && hits<64;a+=0x100000) {
            const size_t n=t-a<0x100000?(size_t)(t-a):0x100000;
            if (rd(pid,a,buf,n)) continue;scanned+=n;
            for (size_t i=0;i+12<=n;i+=4) if (!memcmp(buf+i,needle,12)) {
                float q[12]={0};if (i>=16) memcpy(q,buf+i-16,i+32<=n?48:16);
                printf("HIT %#lx (record start %#lx) prev4(%.3f %.3f %.3f %.3f)\n",(unsigned long)(a+i),(unsigned long)(a+i-16),q[0],q[1],q[2],q[3]);
                if (++hits>=64) break;
            }
        }
    }
    printf("SCAN done: %u hits, %lu MiB scanned\n",hits,(unsigned long)(scanned>>20));free(map);return 0;
}

#if OUTFIT_ALPHA_BIND_TEST && OUTFIT_MESH_EQUIP_TEST
#include "private_alpha.h"
extern const uint8_t private_alpha_blob_start[],private_alpha_blob_end[];
struct private_alpha_resource {
    uint64_t magic,pid,sec,usec,address,bytes,hash,descriptor_address;
    uint8_t descriptor[32];
};
struct private_alpha_binding {
    uint64_t magic,pid,sec,usec,shader,field,before,after,token;
};
static struct private_alpha_binding alpha_binding;
static int private_alpha_scan(pid_t pid,uint64_t address,const uint8_t *wanted,size_t bytes,int *empty,int *same) {
    uint8_t check[4096];*empty=1;*same=1;
    for (size_t off=0;off<bytes;) {
        const size_t n=bytes-off>sizeof(check)?sizeof(check):bytes-off;
        if (rd(pid,address+off,check,n)) return 1;
        if (memcmp(check,wanted+off,n)) *same=0;
        for (size_t i=0;i<n;i++) if (check[i]) *empty=0;
        off+=n;
    }
    return 0;
}
static int private_alpha_pointer(pid_t pid,const struct resource_trace_session *session,int restore) {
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
    uint64_t current=0;
    if (rd(pid,alpha_binding.field,&current,8)) goto done;
    if (restore && current==alpha_binding.before) { result=0;goto done; }
    struct torso_span span={alpha_binding.field,8,(const uint8_t *)&alpha_binding.before,(const uint8_t *)&alpha_binding.after};
    uint8_t scratch[8];const int rc=torso_transfer(&span,1,restore,torso_io_read,torso_io_write,&pid,scratch,sizeof(scratch));
    if (rc) { uncertain=rc==3;goto done; }
    result=0;
done:
    alarm(0);
    if (paused && !uncertain && !resource_trace_identity(pid,session)) (void)kill(pid,SIGCONT);
    if (uncertain) { mesh_geometry_stopped=1;puts("ALPHA pointer rollback uncertain; title left stopped and journals retained"); }
    close(lock);return result;
}
static int private_alpha_begin(pid_t pid,uint64_t base,const struct resource_trace_session *session,
                                const struct resource_pool_memory *pool,const struct actor_binding_state *actor) {
    const size_t bytes=(size_t)(private_alpha_blob_end-private_alpha_blob_start);
    if (bytes!=PRIVATE_ALPHA_BYTES || garment_upload_hash(private_alpha_blob_start,bytes)!=PRIVATE_ALPHA_HASH ||
        !garment_upload_owned(pid,session,pool->address) || !actor->bound ||
        actor->private_shader!=pool->address+MATERIAL_FIXTURE_OFFSET) return 1;
    uint64_t parameters=0,parameter=0,records=0,source_records=0,source_srd=0,old_srd=0,prototype_srd=0,hero=0,token=0;
    uint32_t count=0;uint8_t prototype[32],descriptor[32],again[32];
    if (rd(pid,base+OUTFIT_HERO_GLOBAL,&hero,8) || hero!=actor->hero ||
        rd(pid,actor->fx+0xc0,&count,4) || count!=9 || rd(pid,actor->fx+0xb8,&parameters,8) ||
        rd(pid,parameters+8*16,&parameter,8) || parameter!=PRIVATE_ALPHA_PARAMETER ||
        rd(pid,actor->private_shader+0x30,&records,8) || records!=actor->private_shader+0x100 ||
        rd(pid,actor->source_shader+0x30,&source_records,8) || rd(pid,source_records+8*32+8,&source_srd,8) ||
        rd(pid,records+8*32+8,&old_srd,8) || old_srd!=source_srd || !gpu_pool_cpu_pointer(old_srd) ||
        rd(pid,records+2*32+8,&prototype_srd,8) || prototype_srd!=actor->private_shader+0x4b8 ||
        rd(pid,prototype_srd,prototype,32) || private_alpha_descriptor(descriptor,prototype,pool->address+PRIVATE_ALPHA_OFFSET) ||
        rd(pid,OUTFIT_CONTROL_STATE+offsetof(struct outfit_control,calls),&token,8)) return 1;
    struct private_alpha_resource resource={0};
    resource.magic=UINT64_C(0x315253414f595959);resource.pid=pid;resource.sec=session->sec;resource.usec=session->usec;
    resource.address=pool->address+PRIVATE_ALPHA_OFFSET;resource.bytes=bytes;resource.hash=PRIVATE_ALPHA_HASH;
    resource.descriptor_address=pool->address+PRIVATE_ALPHA_SRD_OFFSET;memcpy(resource.descriptor,descriptor,32);
    int empty=0,same=0,descriptor_empty=0,descriptor_same=0;
#if defined(OUTFIT_SLOT_COMBO) && OUTFIT_SLOT_COMBO
    { /* A combo equip that ended without its restore (hero change during a
       * cutscene) leaves its atlas alpha in place: put the original back. */
      extern const uint8_t slot_combo_alpha_start[];int cempty=0,csame=0;
      if (!private_alpha_scan(pid,resource.address,slot_combo_alpha_start,bytes,&cempty,&csame) && csame) {
          for (size_t off=0;off<bytes;off+=4096) if (wr(pid,resource.address+off,private_alpha_blob_start+off,bytes-off>4096?4096:bytes-off)) return 1;
          puts("ALPHA combo atlas alpha found from an interrupted equip; original bytes rewritten");fflush(stdout);
      } }
#endif
    if (private_alpha_scan(pid,resource.address,private_alpha_blob_start,bytes,&empty,&same) ||
        private_alpha_scan(pid,resource.descriptor_address,descriptor,32,&descriptor_empty,&descriptor_same) ||
        (!empty && !same) || (!descriptor_empty && !descriptor_same)) return 1;
    FILE *old=fopen("/data/yotei-outfit/private-alpha-resource.bin","rb");
    if (old) {
        struct private_alpha_resource previous;const int valid=fread(&previous,1,sizeof(previous),old)==sizeof(previous) && fgetc(old)==EOF;
        fclose(old);if (!valid || memcmp(&previous,&resource,sizeof(resource)) || !same || !descriptor_same) return 1;
    } else {
        if (!empty || !descriptor_empty) return 1;
        const int fd=open("/data/yotei-outfit/private-alpha-resource.bin",O_CREAT|O_EXCL|O_WRONLY,0666);if (fd<0) return 1;
        const int failed=write(fd,&resource,sizeof(resource))!=(ssize_t)sizeof(resource) || fsync(fd);close(fd);if (failed) return 1;
        for (size_t off=0;off<bytes;) {
            const size_t n=bytes-off>4096?4096:bytes-off;
            if (wr(pid,resource.address+off,private_alpha_blob_start+off,n)) return 1;off+=n;
        }
        if (wr(pid,resource.descriptor_address,descriptor,32) || rd(pid,resource.descriptor_address,again,32) || memcmp(again,descriptor,32) ||
            private_alpha_scan(pid,resource.address,private_alpha_blob_start,bytes,&empty,&same) || !same) return 1;
    }
    memset(&alpha_binding,0,sizeof(alpha_binding));alpha_binding.magic=UINT64_C(0x31444e414f595959);
    alpha_binding.pid=pid;alpha_binding.sec=session->sec;alpha_binding.usec=session->usec;alpha_binding.shader=actor->private_shader;
    alpha_binding.field=records+8*32+8;alpha_binding.before=old_srd;alpha_binding.after=resource.descriptor_address;alpha_binding.token=token;
    const int fd=open("/data/yotei-outfit/private-alpha-bind-session.bin",O_CREAT|O_EXCL|O_WRONLY,0666);if (fd<0) return 1;
    const int failed=write(fd,&alpha_binding,sizeof(alpha_binding))!=(ssize_t)sizeof(alpha_binding) || fsync(fd);close(fd);if (failed) return 1;
    if (private_alpha_pointer(pid,session,0)) return 1;
    printf("ALPHA imported BC4 bound to verified g_texalpha slot8: texture=%#lx descriptor=%#lx; old donor pointer retained\n",
        (unsigned long)resource.address,(unsigned long)resource.descriptor_address);fflush(stdout);return 0;
}
static int private_alpha_end(pid_t pid,const struct resource_trace_session *session) {
    if (resource_trace_identity(pid,session) || private_alpha_pointer(pid,session,1)) return 1;
    char archive[192];snprintf(archive,sizeof(archive),"/data/yotei-outfit/private-alpha-bind-session.%lu.bin",(unsigned long)alpha_binding.token);
    if (!access(archive,F_OK) || rename("/data/yotei-outfit/private-alpha-bind-session.bin",archive))
        puts("ALPHA donor pointer restored; bind-session journal archival failed");
    puts("ALPHA original slot8 pointer restored; immutable alpha bytes/SRD retained pending GPU retirement");fflush(stdout);return 0;
}
#endif

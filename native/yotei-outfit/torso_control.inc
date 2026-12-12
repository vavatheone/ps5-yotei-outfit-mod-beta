/* Separate exact-byte mesh experiment. No resident hotkey changes. */
#include "torso_transfer.h"
#include "torso_vm.h"
#include "torso_presets.h"
#define TORSO_PACKAGE "/data/yotei-outfit/torso-patch.bin"
#define TORSO_SIZE1_PACKAGE "/data/yotei-outfit/torso-size1.bin"
#define TORSO_SIZE2_PACKAGE "/data/yotei-outfit/torso-size2.bin"
#define TORSO_SESSION "/data/yotei-outfit/torso-session.bin"
struct torso_header { char magic[8]; uint32_t version, lods, count, size; };
struct torso_record {
    uint32_t lod, kind, attribute, vertices, size, reserved;
    uint64_t identifier, original_hash, replacement_hash;
};
struct torso_journal {
    uint64_t magic, sec, usec, source, package_hash, addresses[18], meshes[6];
    uint32_t pid, size;
};
_Static_assert(sizeof(struct torso_header) == 24, "torso package header");
_Static_assert(sizeof(struct torso_record) == 48, "torso package record");
struct torso_item { struct torso_record record; const uint8_t *before, *after; uint64_t address; };
static volatile sig_atomic_t torso_paused, torso_alarm;
static void torso_emergency(int sig) {
    (void)sig; torso_alarm = 1;
    /* Cleanup owns SIGCONT: do not resume midway through a rollback. */
}
static int torso_identity(pid_t pid, uint64_t *sec, uint64_t *usec, int *status) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, (int)pid};
    union { struct kinfo_proc info; uint8_t bytes[8192]; } result;
    size_t size = sizeof(result);
    if (sysctl(mib, 4, &result, &size, NULL, 0) ||
        size < offsetof(struct kinfo_proc, ki_start) + sizeof(result.info.ki_start) || result.info.ki_pid != pid) return -1;
    *sec = (uint64_t)result.info.ki_start.tv_sec; *usec = (uint64_t)result.info.ki_start.tv_usec;
    *status = result.info.ki_stat; return 0;
}
static int torso_mapped(pid_t pid, uint64_t address, size_t length) {
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_VMMAP, (int)pid};
    size_t size = 0;
    if (!length || address + length < address || sysctl(mib,4,NULL,&size,NULL,0) || !size || size > (16u<<20)) return 0;
    size += size/4;
    uint8_t *bytes = malloc(size);
    if (!bytes || sysctl(mib,4,bytes,&size,NULL,0)) { free(bytes); return 0; }
    uint64_t covered=address;
    for (size_t off=0; off+sizeof(int)<=size;) {
        int entry_size; memcpy(&entry_size,bytes+off,4);
        if (entry_size < (int)(offsetof(struct kinfo_vmentry,kve_protection)+4) || (size_t)entry_size>size-off) break;
        struct kinfo_vmentry entry = {0};
        memcpy(&entry,bytes+off,(size_t)entry_size<sizeof(entry)?(size_t)entry_size:sizeof(entry)); off+=(size_t)entry_size;
        covered=torso_vm_cover(covered,entry.kve_start,entry.kve_end,(unsigned)entry.kve_protection);
        if (covered>=address+length) break;
    }
    free(bytes); return covered>=address+length;
}
static uint8_t *torso_load(const char *path, size_t *length) {
    FILE *file = fopen(path,"rb");
    if (!file) return NULL;
    struct stat st;
    if (fstat(fileno(file),&st) || st.st_size<=0 || st.st_size>(1<<20)) { fclose(file); return NULL; }
    uint8_t *bytes = malloc((size_t)st.st_size);
    if (!bytes || fread(bytes,1,(size_t)st.st_size,file)!=(size_t)st.st_size) { free(bytes); fclose(file); return NULL; }
    *length=(size_t)st.st_size; fclose(file); return bytes;
}
static int torso_parse(const uint8_t *bytes, size_t size, struct torso_item *items) {
    if (size<sizeof(struct torso_header)) return -1;
    struct torso_header header; memcpy(&header,bytes,sizeof(header));
    if (memcmp(header.magic,"YOTOR01\0",8) || header.version!=1 || header.lods!=6 || header.count!=18 || header.size!=size) return -1;
    size_t off=sizeof(header);
    for (unsigned i=0;i<18;i++) {
        if (sizeof(struct torso_record)>size-off) return -1;
        struct torso_record *r=&items[i].record; memcpy(r,bytes+off,sizeof(*r)); off+=sizeof(*r);
        if (r->lod!=i/3 || r->kind!=i%3 || r->reserved || !r->vertices || r->vertices>4096 ||
            r->identifier!=UINT64_C(0x11389628e86da227) || r->attribute>=8 ||
            r->size!=(r->kind?r->vertices*8:24) || r->size>(size-off)/2) return -1;
        items[i].before=bytes+off; items[i].after=bytes+off+r->size; off+=r->size*2;
        if (code_hash(items[i].before,r->size)!=r->original_hash || code_hash(items[i].after,r->size)!=r->replacement_hash) return -1;
    }
    return off==size?0:-1;
}
static int torso_resolve(pid_t pid,uint64_t base,struct torso_item *items,struct torso_journal *journal) {
    struct outfit_control state={0};
    if (model_configure(pid,base,&state,0)) return -1;
    journal->source=state.model_source;
    uint64_t array=0; uint32_t count=0; uint16_t range[2];
    if (rd(pid,state.model_table+64*0x68+8,range,4) || range[0]!=192 || range[1]!=198 ||
        rd(pid,state.model_source+0xc0,&array,8) || rd(pid,state.model_source+0xc8,&count,4) || count!=16552) {
        puts("TORSO group range / mesh table differs"); return -1;
    }
    for (unsigned lod=0;lod<6;lod++) {
        uint64_t mesh,identifier,attrs; uint16_t attr_count;
        if (rd(pid,array+(192+lod)*8,&mesh,8) || !skeleton_cpu_pointer(mesh) ||
            rd(pid,mesh,&identifier,8) || identifier!=UINT64_C(0x11389628e86da227) ||
            rd(pid,mesh+0x60,&attrs,8) || rd(pid,mesh+0x70,&attr_count,2) || attr_count!=8) {
            printf("TORSO mesh identity refused lod=%u\n",lod); return -1;
        }
        journal->meshes[lod]=mesh;
        for (unsigned kind=0;kind<3;kind++) {
            unsigned i=lod*3+kind; struct torso_item *item=&items[i];
            uint64_t address=mesh+0x20;
            if (kind) {
                struct { uint64_t pointer; uint32_t format,gpu_format,stride,count; } attr={0};
                if (rd(pid,attrs+item->record.attribute*24,&attr,sizeof(attr)) ||
                    attr.format!=(kind==1?66u:51u) || attr.stride!=8 || attr.count!=item->record.vertices ||
                    attr.pointer<UINT64_C(0x9000000000) || attr.pointer+item->record.size>UINT64_C(0xa000000000)) {
                    printf("TORSO attribute refused lod=%u kind=%u pointer=%#lx format=%u stride=%u vertices=%u\n",
                        lod,kind,(unsigned long)attr.pointer,attr.format,attr.stride,attr.count); return -1;
                }
                address=attr.pointer;
            }
            if (!torso_mapped(pid,address,item->record.size)) {
                printf("TORSO mapping refused lod=%u kind=%u address=%#lx bytes=%u\n",
                    lod,kind,(unsigned long)address,item->record.size); return -1;
            }
            item->address=address; journal->addresses[i]=address;
        }
    }
    for (unsigned i=0;i<18;i++) for (unsigned j=0;j<i;j++)
        if (items[i].address<items[j].address+items[j].record.size && items[j].address<items[i].address+items[i].record.size) return -1;
    return 0;
}
/* Live streams hold exactly the patched bytes (the game moved the model). */
static int torso_check_patched(pid_t pid,struct torso_item *items) {
    uint8_t buffer[32768];
    for (unsigned i=0;i<18;i++) {
        size_t size=items[i].record.size;
        if (size>sizeof(buffer) || rd(pid,items[i].address,buffer,size) || memcmp(buffer,items[i].after,size)) return -1;
    }
    return 0;
}
static int torso_check_bytes(pid_t pid,struct torso_item *items,int restore) {
    uint8_t buffer[32768];
    for (unsigned i=0;i<18;i++) {
        size_t size=items[i].record.size;
        if (size>sizeof(buffer) || rd(pid,items[i].address,buffer,size)) return -1;
        if (!restore) { if (memcmp(buffer,items[i].before,size)) return -1; }
        else for (size_t j=0;j<size;j++)
            if (buffer[j]!=items[i].before[j] && buffer[j]!=items[i].after[j]) return -1;
    }
    return 0;
}
static int torso_io_read(void *ctx,uint64_t address,void *bytes,size_t size) {
    return rd(*(pid_t *)ctx,address,bytes,size);
}
/* Page-chunked: one large unaligned wr() corrupts page tails next to the
 * torso streams (it left persistent tiled marks on the back skin texture). */
static int torso_io_write(void *ctx,uint64_t address,const void *bytes,size_t size) {
    const uint8_t *p=bytes;
    while (size) {
        size_t n=4096-(size_t)(address&4095); if (n>size) n=size;
        if (wr(*(pid_t *)ctx,address,p,n)) return 1;
        address+=n; p+=n; size-=n;
    }
    return 0;
}
static void torso_expire_dead_session(pid_t pid,uint64_t sec,uint64_t usec) {
    size_t size=0; uint8_t *bytes=torso_load(TORSO_SESSION,&size);
    if (!bytes) return;
    if (size>=sizeof(struct torso_journal)) {
        struct torso_journal old; memcpy(&old,bytes,sizeof(old));
        if (old.magic==UINT64_C(0x314e52554f544f59) && old.pid && old.size==size-sizeof(old) &&
            old.package_hash==code_hash(bytes+sizeof(old),old.size)) {
            int dead=old.pid==(uint32_t)pid && (old.sec!=sec || old.usec!=usec);
            if (old.pid!=(uint32_t)pid) {
                /* PIDs are reused: the journal's process is gone unless a process
                 * with that PID still has the journal's exact start time. */
                uint64_t s2=0,u2=0; int st=0;
                if (torso_identity((pid_t)old.pid,&s2,&u2,&st) || s2!=old.sec || u2!=old.usec) dead=1;
            }
            if (dead && !unlink(TORSO_SESSION)) puts("TORSO expired journal for an exited game process");
        }
    }
    free(bytes);
}
static const char *torso_package_path(unsigned preset) {
    if (preset==2) return TORSO_SIZE2_PACKAGE;
    return access(TORSO_SIZE1_PACKAGE,R_OK)?TORSO_PACKAGE:TORSO_SIZE1_PACKAGE;
}
static int torso_run_profile(pid_t pid,uint64_t base,int mode,unsigned preset) {
    const int restoring=mode==19;
    int result=1,lock=-1,session_fd=-1,status=0;
    uint8_t *loaded=NULL; size_t loaded_size=0;
    struct torso_journal saved={0}, current={0}; struct torso_item items[18]={0};
    lock=open("/data/yotei-outfit/torso.lock",O_RDWR|O_CREAT,0666);
    if (lock<0 || flock(lock,LOCK_EX|LOCK_NB)) goto done;
    if (!restoring && (preset<1 || preset>2)) goto done;
    loaded=torso_load(restoring?TORSO_SESSION:torso_package_path(preset),&loaded_size);
    if (!loaded) { puts("TORSO package/session unavailable"); goto done; }
    const uint8_t *package=loaded; size_t package_size=loaded_size;
    if (restoring) {
        if (loaded_size<sizeof(saved)) goto done;
        memcpy(&saved,loaded,sizeof(saved)); package+=sizeof(saved); package_size-=sizeof(saved);
        if (saved.magic!=UINT64_C(0x314e52554f544f59) || saved.pid!=(uint32_t)pid || saved.size!=package_size ||
            saved.package_hash!=code_hash(package,package_size)) goto done;
    }
    if (torso_parse(package,package_size,items) || torso_identity(pid,&current.sec,&current.usec,&status) || status==4 ||
        torso_resolve(pid,base,items,&current)) { puts("TORSO live mesh/schema/mapping preflight refused"); goto done; }
    current.pid=(uint32_t)pid; current.size=(uint32_t)package_size;
    current.package_hash=code_hash(package,package_size); current.magic=UINT64_C(0x314e52554f544f59);
    if (restoring && memcmp(&current,&saved,sizeof(saved))) {
        /* Same game process, but the game rebuilt the body model (load,
         * respawn, cutscene): the patched buffers are gone. If the live model
         * holds the exact originals, the journal is obsolete -> preset 0. */
        if (current.pid==saved.pid && current.sec==saved.sec && current.usec==saved.usec &&
            (current.source!=saved.source || memcmp(current.meshes,saved.meshes,sizeof(saved.meshes)) ||
             memcmp(current.addresses,saved.addresses,sizeof(saved.addresses))) &&
            !torso_check_bytes(pid,items,0)) {
            (void)unlink(TORSO_SESSION);
            puts("TORSO body model was rebuilt by the game (originals live); obsolete journal dropped");
            result=0; goto done;
        }
        if (current.pid==saved.pid && current.sec==saved.sec && current.usec==saved.usec &&
            !torso_check_patched(pid,items)) {
            /* The game moved the model and carried our patch along: adopt the
             * new location and restore it normally. */
            puts("TORSO body model moved with the patch; restoring at its new location");
            saved=current;
        } else {
            printf("TORSO session ownership differs (pid %u/%u source %#lx/%#lx); live blocks:",current.pid,saved.pid,
                (unsigned long)current.source,(unsigned long)saved.source);
            static uint8_t probe[32768];
            for (unsigned i=0;i<18;i++) {
                size_t size=items[i].record.size; char k='?';
                if (size<=sizeof(probe) && !rd(pid,items[i].address,probe,size))
                    k=!memcmp(probe,items[i].before,size)?'o':!memcmp(probe,items[i].after,size)?'p':'x';
                printf(" %c",k);
            }
            puts(""); goto done;
        }
    }
    if (torso_check_bytes(pid,items,restoring)) { puts("TORSO stream bytes differ from exact package originals/owned patch"); goto done; }
    printf("TORSO preflight OK pid=%d source=%#lx; six LODs, positions/frames/bounds\n",(int)pid,(unsigned long)current.source);
    if (mode==17) { result=0; goto done; }
    if (!restoring) {
        struct outfit_control state; uint32_t native_event=0;
        if (rd(pid,OUTFIT_CONTROL_STATE,&state,sizeof(state)) || state.magic!=OUTFIT_CONTROL_MAGIC ||
            !state.model_active || state.model_source!=current.source ||
            rd(pid,base+0x50927c0,&native_event,4) || native_event) {
            puts("TORSO apply needs the spa preset active outside a native appearance event"); goto done;
        }
        torso_expire_dead_session(pid,current.sec,current.usec);
        session_fd=open(TORSO_SESSION,O_WRONLY|O_CREAT|O_EXCL,0666);
        if (session_fd<0) { puts("TORSO session exists; restore before another apply"); goto done; }
        if (write(session_fd,&current,sizeof(current))!=(ssize_t)sizeof(current) ||
            write(session_fd,package,package_size)!=(ssize_t)package_size || fsync(session_fd)) goto done;
        close(session_fd); session_fd=-1;
    }
    torso_alarm=0;
    signal(SIGALRM,torso_emergency); signal(SIGINT,torso_emergency); signal(SIGTERM,torso_emergency);
    /* Stop CPU submission, let queued work finish, then recheck bytes/identity.
     * GPU cache visibility is evaluated by the bounded live pulse, not assumed. */
#ifndef OUTFIT_TORSO_LIVE
#define OUTFIT_TORSO_LIVE 0
#endif
#if OUTFIT_TORSO_LIVE
    /* Live swap: pausing the title for ~1 s left tiles of a runtime skin
     * texture half-updated (persistent angular marks on the back). The
     * write is small; at most one frame mixes old/new chest data. */
    alarm(3);
    (void)status;
#else
    torso_paused=1;
    if (kill(pid,SIGSTOP)) { torso_paused=0; puts("TORSO could not stop title; no writes"); goto done; }
    alarm(3);
    for (unsigned i=0;i<50;i++) {
        uint64_t sec,usec;
        if (torso_identity(pid,&sec,&usec,&status) || sec!=current.sec || usec!=current.usec || torso_alarm) goto done;
        if (status==4) break;
        usleep(10000);
    }
    if (status!=4) goto done;
    usleep(250000);
#endif
    struct torso_journal stopped={0};
    if (torso_alarm || torso_resolve(pid,base,items,&stopped) || stopped.source!=current.source ||
        memcmp(stopped.meshes,current.meshes,sizeof(stopped.meshes)) ||
        memcmp(stopped.addresses,current.addresses,sizeof(stopped.addresses)) || torso_check_bytes(pid,items,restoring)) goto done;
    struct torso_span spans[18]; uint8_t scratch[32768];
    for (unsigned i=0;i<18;i++) spans[i]=(struct torso_span){items[i].address,items[i].record.size,items[i].before,items[i].after};
    if (torso_alarm) goto done;
    int transfer=torso_transfer(spans,18,restoring,torso_io_read,torso_io_write,&pid,scratch,sizeof(scratch));
    if (transfer) {
        printf("TORSO transaction result=%d (1=no writes,2=original rollback verified,3=retain journal)\n",transfer);
        if (transfer==2) (void)unlink(TORSO_SESSION);
        goto done;
    }
    alarm(0); (void)kill(pid,SIGCONT); torso_paused=0;
    if (restoring) { (void)unlink(TORSO_SESSION); puts("TORSO originals restored and verified"); }
    else puts("TORSO applied and CPU readback verified; GPU result requires visual check");
    result=0;
done:
    alarm(0);
    if (torso_paused) { (void)kill(pid,SIGCONT); torso_paused=0; }
    if (session_fd>=0) close(session_fd);
    free(loaded);
    if (lock>=0) close(lock);
    return result;
}

static int torso_run(pid_t pid,uint64_t base,int mode) { return torso_run_profile(pid,base,mode,1); }

/* Classification only: actual restore revalidates the complete saved package,
 * process identity, mesh pointers and bytes before modifying the game. */
static int torso_current_preset(void) {
    FILE *file=fopen(TORSO_SESSION,"rb");
    if (!file) return errno==ENOENT?0:-1;
    struct torso_journal journal; struct stat st;
    const int valid=!fstat(fileno(file),&st) && fread(&journal,1,sizeof(journal),file)==sizeof(journal) &&
        journal.magic==UINT64_C(0x314e52554f544f59) && journal.size==(uint64_t)st.st_size-sizeof(journal);
    fclose(file);
    if (!valid) return -1;
    static uint64_t package_hashes[2];
    for (unsigned preset=1;preset<=2;preset++) {
        if (!package_hashes[preset-1]) {
            size_t size=0; uint8_t *package=torso_load(torso_package_path(preset),&size);
            if (package) { package_hashes[preset-1]=code_hash(package,size); free(package); }
        }
        if (package_hashes[preset-1] && package_hashes[preset-1]==journal.package_hash) return (int)preset;
    }
    return -1;
}
struct torso_select_context { pid_t pid; uint64_t base; };
static int torso_select_native(void *opaque,int mode,unsigned preset) {
    struct torso_select_context *context=opaque;
    return torso_run_profile(context->pid,context->base,mode,preset);
}

static int torso_state_word(pid_t pid,size_t offset,uint32_t value) {
    return wr(pid,OUTFIT_CONTROL_STATE+offset,&value,sizeof(value));
}
/* Mesh writes execute in the payload process, never inside scePadReadState.
 * The in-game hook only publishes a one-deep request and consumes the chord. */
static void torso_hotkey_poll(pid_t pid,uint64_t base) {
    static unsigned restore_backoff;
    struct outfit_control s; uint64_t got=0;
    if (rd(pid,OUTFIT_CONTROL_STATE,&s,sizeof(s)) || s.magic!=OUTFIT_CONTROL_MAGIC ||
        s.base!=base || s.revision!=OUTFIT_CONTROL_REVISION ||
        rd(pid,base+OUTFIT_PAD_GOT,&got,8) || got!=OUTFIT_CONTROL_CODE) return;
    const uint32_t enabled=!access(torso_package_path(1),R_OK) && !access(torso_package_path(2),R_OK);
    if (s.torso_enabled!=enabled)
        (void)torso_state_word(pid,offsetof(struct outfit_control,torso_enabled),enabled);
    const int pending=s.torso_request!=s.torso_ack;
    if (!enabled && !pending) return;
    if (pending) {
        uint64_t sec,usec; int status;
        if (!torso_identity(pid,&sec,&usec,&status)) torso_expire_dead_session(pid,sec,usec);
    }
    int selected=torso_current_preset();
    if (selected<0) {
        (void)torso_state_word(pid,offsetof(struct outfit_control,torso_status),4);
        if (pending) (void)torso_state_word(pid,offsetof(struct outfit_control,torso_ack),s.torso_request);
        return;
    }
    uint32_t active=(uint32_t)selected;
    if (s.torso_active!=active)
        (void)torso_state_word(pid,offsetof(struct outfit_control,torso_active),active);
    if (restore_backoff) restore_backoff--;
    int garment=0;
    { FILE *marker=fopen(OUTFIT_GARMENT_ACTIVE,"r");int owner=0;
      if (marker) { if (fscanf(marker,"%d",&owner)==1 && owner==(int)pid) garment=1;fclose(marker); } }
    /* model_active is cleared by an imported-garment preview; keep the chest. */
    const int automatic=active && !s.model_active && !restore_backoff && !garment;
    if (!pending && !automatic) return;
    const unsigned wanted=automatic?0:torso_next_preset(active);
    (void)torso_state_word(pid,offsetof(struct outfit_control,torso_status),1);
    struct torso_select_context context={pid,base};
    const int rc=torso_select_preset(active,wanted,torso_select_native,&context);
    selected=torso_current_preset();
    if (selected>=0) active=(uint32_t)selected;
    (void)torso_state_word(pid,offsetof(struct outfit_control,torso_active),active);
    (void)torso_state_word(pid,offsetof(struct outfit_control,torso_status),rc?4u:(active?2u:3u));
    if (pending) (void)torso_state_word(pid,offsetof(struct outfit_control,torso_ack),s.torso_request);
    if (rc && automatic) restore_backoff=50;
    printf("TORSO HOTKEY request=%u wanted=%u result=%d chest=%u automatic=%d\n",s.torso_request,wanted,rc,active,automatic);
}

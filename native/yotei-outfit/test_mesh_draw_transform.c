/* Execute the title's leaf AVX/FMA transform routine on an x86-64 host (including
 * Rosetta with AVX/FMA support). Unicorn 2.1.4 rejects its vbroadcastss instruction.
 * This checks the binding-entry/mesh quantization ABI, not rendering or PS5 timing.
 * Usage: test_mesh_draw_transform title.elf native-private-mesh.bin */
#include <cpuid.h>
#include <fcntl.h>
#include <immintrin.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static uint64_t q(const uint8_t *p,size_t o) { uint64_t v;memcpy(&v,p+o,8);return v; }
static uint16_t h(const uint8_t *p,size_t o) { uint16_t v;memcpy(&v,p+o,2);return v; }
static void pointer(uint8_t *p,size_t o,void *v) { memcpy(p+o,&v,8); }
static void die(const char *why) { perror(why);exit(1); }
static void exact(int fd,void *p,size_t n,uint64_t off) {
    if (pread(fd,p,n,(off_t)off)!=(ssize_t)n) die("short input read");
}
static void load_page(int fd,const uint8_t *header,uint64_t image_va,int code) {
    uint64_t phoff=q(header,0x20);unsigned phsize=h(header,0x36),phnum=h(header,0x38);
    uint8_t ph[56];int found=0;
    void *address=(void *)(uintptr_t)(image_va+0x400000);
    void *mapped=mmap(address,4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON|MAP_FIXED,-1,0);
    if (mapped!=address) die("fixed test page mapping");
    for (unsigned i=0;i<phnum;i++) {
        exact(fd,ph,sizeof(ph),phoff+(uint64_t)i*phsize);
        uint32_t type;memcpy(&type,ph,4);
        if (type==1 && image_va>=q(ph,16) && image_va+4096<=q(ph,16)+q(ph,32)) {
            exact(fd,mapped,4096,q(ph,8)+image_va-q(ph,16));found=1;break;
        }
    }
    if (!found) { fputs("requested native page not in ELF PT_LOAD\n",stderr);exit(1); }
    if (mprotect(mapped,4096,PROT_READ|(code?PROT_EXEC:0))) die("test page protection");
}
int main(int argc,char **argv) {
    if (argc!=3) { fprintf(stderr,"usage: %s title.elf native-private-mesh.bin\n",argv[0]);return 2; }
    unsigned eax,ebx,ecx,edx;
    if (!__get_cpuid(1,&eax,&ebx,&ecx,&edx) || !(ecx&bit_AVX) || !(ecx&bit_FMA) || !(ecx&bit_OSXSAVE)) {
        fputs("UNSUPPORTED: host AVX/FMA/OSXSAVE unavailable; native transform not tested\n",stderr);return 77;
    }
    if ((_xgetbv(0)&6)!=6) { fputs("UNSUPPORTED: host YMM state unavailable\n",stderr);return 77; }
    int fd=open(argv[1],O_RDONLY);if (fd<0) die("open ELF");
    uint8_t header[64];exact(fd,header,sizeof(header),0);
    if (memcmp(header,"\177ELF\2\1",6)) { fputs("expected ELF64 LE\n",stderr);return 1; }
    load_page(fd,header,0xc53000,1);load_page(fd,header,0xc54000,1);
    load_page(fd,header,0x1a99000,0);load_page(fd,header,0x1aa6000,0);close(fd);
    fd=open(argv[2],O_RDONLY);if (fd<0) die("open private mesh");
    _Alignas(32) uint8_t payload[3072];exact(fd,payload,sizeof(payload),0);
    uint8_t extra;if (pread(fd,&extra,1,sizeof(payload))!=0) { fputs("unexpected private mesh size\n",stderr);return 1; }close(fd);
    _Alignas(32) uint8_t manager[0xd0]={0},definition[0x20]={0},owner[0x300]={0},metadata[16]={0},binding[32]={0};
    _Alignas(32) float transform[12]={1,0,0,0,0,1,0,0,0,0,1,0};
    _Alignas(32) float poses[32]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1,1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    _Alignas(32) float output[16];
    pointer(manager,0x48,definition);pointer(definition,0x10,transform);
    pointer(manager,0x68,owner);pointer(owner,0x268,poses);pointer(manager,0xc8,metadata);
    uint32_t indices=0x00010000;memcpy(binding+0x1c,&indices,4);
    typedef void (*native_transform)(void *,void *,void *,__m128,__m128);
    native_transform run=(native_transform)(uintptr_t)(0x400000+0xc53d80);
    for (unsigned lod=0;lod<6;lod++) {
        uint8_t *mesh=payload+lod*512;float position[4];memcpy(position,mesh+0x38,16);
        if ((mesh[0x1d]&0x20) || h(mesh,0x70)!=7 || mesh[0x7c]!=7) {
            fputs("unsupported private mesh/control branch\n",stderr);return 1;
        }
        pointer(binding,0,mesh);memset(output,0xa5,sizeof(output));
        run(output,manager,binding,_mm_setzero_ps(),_mm_setzero_ps());
        float s=position[3],expected[16]={s,0,0,0,0,s,0,0,0,0,s,0,position[0],position[1],position[2],1};
        for (unsigned i=0;i<16;i++) if (!isfinite(output[i]) || fabsf(output[i]-expected[i])>0.00001f) {
            fprintf(stderr,"LOD%u matrix[%u]: native=%g expected=%g\n",lod,i,output[i],expected[i]);return 1;
        }
    }
    puts("Native draw transform passed: six private mesh records, identity pose, imported offset/scale ABI");
    return 0;
}

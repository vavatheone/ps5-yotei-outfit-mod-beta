#ifndef YOTEI_PRIVATE_ALPHA_H
#define YOTEI_PRIVATE_ALPHA_H
#include <stdint.h>
#include <string.h>
#define PRIVATE_ALPHA_OFFSET UINT64_C(0x450000)
#define PRIVATE_ALPHA_BYTES UINT64_C(0xab000)
#define PRIVATE_ALPHA_HASH UINT64_C(0xe57fc3090dfce511)
#define PRIVATE_ALPHA_SRD_OFFSET UINT64_C(0x600800)
#define PRIVATE_ALPHA_PARAMETER UINT64_C(0x29c702a1bdb9f131)
_Static_assert(PRIVATE_ALPHA_OFFSET+PRIVATE_ALPHA_BYTES<UINT64_C(0x600000),"alpha must precede material fixture");
_Static_assert(PRIVATE_ALPHA_SRD_OFFSET+32<UINT64_C(0x601000),"alpha descriptor must precede actor CPU snapshots");
static inline int private_alpha_descriptor(uint8_t output[32],const uint8_t prototype[32],uint64_t address) {
    uint32_t words[8];memcpy(words,prototype,32);
    const uint32_t width=(((words[2]&4095)<<2)|(words[1]>>30))+1,height=((words[2]>>14)&16383)+1;
    if (!address || address>>48 || address&255 || ((words[1]>>20)&511)!=175 || width!=1024 || height!=1024 ||
        words[3]>>28!=9 || ((words[3]>>20)&31)!=5 || ((words[3]>>16)&15)!=10 ||
        ((words[3]>>12)&15) || (words[6]&(1u<<21))) return 1;
    words[0]=(uint32_t)(address>>8);words[1]=(words[1]&~255u)|(uint32_t)(address>>40);
    memcpy(output,words,32);return 0;
}
#endif

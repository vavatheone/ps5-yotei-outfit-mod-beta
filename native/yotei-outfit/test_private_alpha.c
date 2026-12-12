#include <assert.h>
#include <stdio.h>
#include "private_alpha.h"
int main(void) {
    const uint32_t original[8]={0xb49a1340,0xcaf00000,0x00ffc0ff,0x905a0324,0,0x7000a0,0,0};
    uint8_t descriptor[32],prototype[32];memcpy(prototype,original,32);
    assert(!private_alpha_descriptor(descriptor,prototype,UINT64_C(0xb49a370000)));
    uint32_t actual[8];memcpy(actual,descriptor,32);
    assert(actual[0]==0xb49a3700 && actual[1]==0xcaf00000 && !memcmp(actual+2,original+2,24));
    assert(!memcmp(prototype,original,32));
    assert(private_alpha_descriptor(descriptor,prototype,UINT64_C(0xb49a370001)));
    prototype[6]^=0x10;assert(private_alpha_descriptor(descriptor,prototype,UINT64_C(0xb49a370000)));
    memcpy(prototype,original,32);prototype[8]=0;assert(private_alpha_descriptor(descriptor,prototype,UINT64_C(0xb49a370000)));
    puts("private alpha SRD relocation, source preservation and refusal checks passed");
}

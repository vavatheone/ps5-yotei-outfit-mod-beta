#ifndef YOTEI_TORSO_VM_H
#define YOTEI_TORSO_VM_H
#include <stdint.h>
/* VM entries arrive in address order. A stream may cross adjacent entries;
 * advance only through contiguous readable/writable, non-executable coverage. */
static inline uint64_t torso_vm_cover(uint64_t cursor,uint64_t start,uint64_t end,unsigned protection) {
    return start<=cursor && cursor<end && (protection&3)==3 && !(protection&4)?end:cursor;
}
#endif

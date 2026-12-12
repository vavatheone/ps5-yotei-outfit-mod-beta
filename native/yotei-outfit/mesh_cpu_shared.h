#ifndef YOTEI_MESH_CPU_SHARED_H
#define YOTEI_MESH_CPU_SHARED_H
#include <stdint.h>
#define MESH_CPU_CODE UINT64_C(0x757ef20)
#define MESH_CPU_CODE_BYTES 0xe0u
#define MESH_CPU_STATE_OFFSET UINT64_C(0x702000)
#define MESH_CPU_MAGIC UINT64_C(0x59594d43)
struct mesh_cpu_state {
    uint64_t magic,get_tid,expected_tid,address,function,output,manager,binding;
    uint32_t request,status;
};
#endif

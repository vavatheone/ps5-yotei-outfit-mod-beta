#ifndef YOTEI_RESOURCE_POOL_MEMORY_H
#define YOTEI_RESOURCE_POOL_MEMORY_H
#include <stdint.h>
#define RESOURCE_POOL_CODE UINT64_C(0x757d640)
#define RESOURCE_POOL_STATE UINT64_C(0x757fd00)
#define RESOURCE_POOL_MAGIC UINT64_C(0x314d5047524f5959)
#define RESOURCE_POOL_TEST_PAGES 64u
#define MATERIAL_FIXTURE_OFFSET UINT64_C(0x600000)
struct resource_material_test {
    uint64_t register_fn,unregister_fn,hero,mesh_set,source_mesh,source_shader,source_fx;
    uint32_t status,registered,bank,count,source_handle,sentinel,handle,bank_before,bank_after,verified;
};
struct resource_pool_memory {
    uint64_t magic,get_tid,expected_tid,root,reserve_fn,release_fn,batch_fn;
    uint64_t address,released_address;
    uint32_t request,status,owned_pages,mapped_pages;
    int32_t rc,processed;
    uint32_t before_pages,after_pages,probe_ok,release_before;
    uint16_t ids[RESOURCE_POOL_TEST_PAGES];
    struct resource_material_test material;
};
struct resource_pool_map {
    uint64_t start,offset,length;
    uint32_t protection;
    uint8_t operation,type;
    uint16_t reserved;
};
_Static_assert(sizeof(struct resource_pool_map)==32,"native batch map entry");
#endif

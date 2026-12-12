/* Guarded mesh native-call RPC. The CPU fixture passes only owned transform
 * data; the separate equip loader requests the verified native group toggle.
 * This component never writes actor mesh pointers itself. */
#include "mesh_cpu_shared.h"
#include "resource_pool_memory.h"
__attribute__((section(".entry"),used,noinline))
uint64_t mesh_cpu_poll(void) {
    uintptr_t address;
    __asm__("movabs $0x1122334455667788, %0" : "=r"(address));
    volatile struct mesh_cpu_state *s=(void *)address;
    const uint64_t tid=((uint64_t (*)(void))(uintptr_t)s->get_tid)();
    if (!s->request) return tid;
    const volatile struct resource_pool_memory *pool=(void *)(uintptr_t)RESOURCE_POOL_STATE;
    s->status=4;
    if (s->magic!=MESH_CPU_MAGIC || tid!=s->expected_tid || pool->address!=s->address ||
        pool->owned_pages!=64 || pool->mapped_pages!=64) goto done;
    s->status=5;
    /* The leaf native ABI also consumes two zero camera-offset vectors.
     * This general-register-only wrapper does not otherwise use vector state. */
    __asm__ volatile("vxorps %xmm0, %xmm0, %xmm0; vxorps %xmm1, %xmm1, %xmm1");
    ((void (*)(void *,void *,void *))(uintptr_t)s->function)((void *)(uintptr_t)s->output,
        (void *)(uintptr_t)s->manager,(void *)(uintptr_t)s->binding);
    s->status=2;
done:
    __atomic_store_n(&s->request,0,__ATOMIC_RELEASE);return tid;
}

"""Exercise the compiled input-hook memory transaction under x86 emulation."""
import unittest

from test_model_hook import ModelMachine


class MemoryMachine(ModelMachine):
    FUNCTIONS=tuple(0x8000004000+i*0x100 for i in range(5))
    PRIVATE=0x1100000000

    def __init__(self):
        super().__init__()
        self.fail_alloc=self.fail_map=self.fail_unmap=self.fail_release=False
        self.fail_high=False
        self.memory_events=[]
        self.available_queries=0
        for pointer,function in zip(self.FUNCTIONS,(self.alloc_direct,self.map_direct,self.unmap_direct,self.release_direct,self.direct_size)):
            self.map(pointer&~0xfff,0x1000)
            self.uc.mem_write(pointer,b"\xc3")
            self.native[pointer]=function
        state=self.state()
        for name,pointer in zip(("garment_alloc_fn","garment_map_fn","garment_unmap_fn","garment_release_fn","garment_dms_fn"),self.FUNCTIONS):
            setattr(state,name,pointer)
        available=self.FUNCTIONS[0]+0x500
        self.uc.mem_write(available,b"\xc3"); self.native[available]=self.available_direct
        state.garment_available_fn=available
        self.uc.mem_write(self.STATE,bytes(state))

    def direct_size(self,*_): return 0x180000000

    def available_direct(self,start,end,alignment,address,size,*_):
        assert (start,end,alignment)==(0,0x180000000,0x20000)
        self.available_queries+=1
        self.q(address,0x170000000); self.q(size,0x1000000)
        return 0

    def alloc_direct(self,start,end,size,alignment,kind,physical):
        self.memory_events.append("allocate")
        assert start in (0,0x160000000)
        assert (end,size,alignment,kind)==(0x180000000,0x800000,0x20000,12)
        if self.fail_alloc: return 0x8002000c
        if self.fail_high and start: return 0x80020023
        self.q(physical,0x170000000)
        return 0

    def map_direct(self,address,size,protection,flags,physical,alignment):
        self.memory_events.append("map")
        assert (size,protection,flags,physical,alignment)==(0x800000,0x33,0,0x170000000,0x20000)
        if self.fail_map: return 0x8002000c
        self.q(address,self.PRIVATE)
        return 0

    def unmap_direct(self,address,size,*_):
        self.memory_events.append("unmap")
        assert (address,size)==(self.PRIVATE,0x800000)
        return 0x8002000c if self.fail_unmap else 0

    def release_direct(self,physical,size,*_):
        self.memory_events.append("release")
        assert (physical,size)==(0x170000000,0x800000)
        return 0x8002000c if self.fail_release else 0

    def request(self,command):
        state=self.state(); state.garment_memory_command=command
        self.uc.mem_write(self.STATE,bytes(state))
        return self.sample()


class MemoryTests(unittest.TestCase):
    def test_available_memory_query_does_not_allocate(self):
        machine=MemoryMachine(); state=machine.request(3)
        self.assertEqual(state.garment_memory_status,5)
        self.assertEqual(state.garment_available_bytes,0x1000000)
        self.assertEqual(machine.available_queries,1)
        self.assertEqual(machine.memory_events,[])

    def test_allocate_map_then_unmap_release_exact_owned_range(self):
        machine=MemoryMachine(); state=machine.request(1)
        self.assertEqual((state.garment_memory_status,state.garment_memory_address,state.garment_memory_bytes),(2,machine.PRIVATE,0x800000))
        self.assertEqual(state.garment_memory_command,0)
        state=machine.request(2)
        self.assertEqual((state.garment_memory_status,state.garment_memory_address,state.garment_memory_bytes),(3,0,0))
        self.assertEqual(machine.memory_events,["allocate","map","unmap","release"])

    def test_allocation_failure_never_maps_or_releases_unowned_memory(self):
        machine=MemoryMachine(); machine.fail_alloc=True
        state=machine.request(1)
        self.assertEqual((state.garment_memory_status,state.garment_memory_bytes),(4,0))
        self.assertEqual(machine.memory_events,["allocate","allocate"])

    def test_loaded_title_can_use_normal_free_range_when_high_window_is_full(self):
        machine=MemoryMachine(); machine.fail_high=True
        state=machine.request(1)
        self.assertEqual(state.garment_memory_status,2)
        self.assertEqual(machine.memory_events,["allocate","allocate","map"])
        machine.request(2)

    def test_map_failure_rolls_back_allocation(self):
        machine=MemoryMachine(); machine.fail_map=True
        state=machine.request(1)
        self.assertEqual((state.garment_memory_status,state.garment_memory_bytes),(4,0))
        self.assertEqual(machine.memory_events,["allocate","map","release"])

    def test_failed_rollback_retains_ownership_for_later_release(self):
        machine=MemoryMachine(); machine.fail_map=machine.fail_release=True
        state=machine.request(1)
        self.assertEqual(state.garment_memory_bytes,0x800000)
        machine.fail_release=False
        state=machine.request(2)
        self.assertEqual((state.garment_memory_status,state.garment_memory_bytes),(3,0))

    def test_unmap_failure_does_not_release_mapped_physical_memory(self):
        machine=MemoryMachine(); machine.request(1); machine.fail_unmap=True
        state=machine.request(2)
        self.assertEqual((state.garment_memory_status,state.garment_memory_address),(4,machine.PRIVATE))
        self.assertNotIn("release",machine.memory_events)

    def test_release_failure_does_not_repeat_successful_unmap(self):
        machine=MemoryMachine(); machine.request(1); machine.fail_release=True
        state=machine.request(2)
        self.assertEqual((state.garment_memory_address,state.garment_memory_bytes),(0,0x800000))
        machine.fail_release=False; machine.request(2)
        self.assertEqual(machine.memory_events.count("unmap"),1)

    def test_second_allocate_refused_until_release(self):
        machine=MemoryMachine(); machine.request(1)
        state=machine.request(1)
        self.assertEqual(state.garment_memory_status,4)
        self.assertEqual(machine.memory_events.count("allocate"),1)

    def test_no_memory_call_on_wrong_thread(self):
        machine=MemoryMachine(); state=machine.state(); state.allowed_tid+=1
        machine.uc.mem_write(machine.STATE,bytes(state))
        state=machine.request(1)
        self.assertEqual(state.garment_memory_command,1)
        self.assertEqual(machine.memory_events,[])


if __name__=="__main__": unittest.main()

"""Exercise the compiled post-wait pool-memory transaction and failure recovery."""
import ctypes
from pathlib import Path
import struct
import unittest

from unicorn import Uc,UC_ARCH_X86,UC_MODE_64,UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_RAX,UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RCX,UC_X86_REG_RIP,UC_X86_REG_RSP

Q=ctypes.c_uint64;U=ctypes.c_uint32;I=ctypes.c_int32
class Material(ctypes.LittleEndianStructure):
    _fields_=[(name,Q) for name in ("register_fn","unregister_fn","hero","mesh_set","source_mesh","source_shader","source_fx")]
    _fields_ += [(name,U) for name in ("status","registered","bank","count","source_handle","sentinel","handle","bank_before","bank_after","verified")]
class State(ctypes.LittleEndianStructure):
    _fields_=[(name,Q) for name in ("magic","get_tid","expected_tid","root","reserve_fn","release_fn","batch_fn","address","released_address")]
    _fields_ += [(name,U) for name in ("request","status","owned_pages","mapped_pages")]
    _fields_ += [("rc",I),("processed",I)]
    _fields_ += [(name,U) for name in ("before_pages","after_pages","probe_ok","release_before")]
    _fields_ += [("ids",ctypes.c_uint16*64)]
    _fields_ += [("material",Material)]

class Machine:
    CODE,STATE,ROOT=0x757d640,0x757fd00,0x7550f20
    TID,RESERVE,RELEASE,BATCH,EXIT=tuple(0x8000000000+i*0x1000 for i in range(1,6))
    STACK,IDS,VA=0x7000000000,0x1000100000,0xb499f20000
    def __init__(self):
        self.uc=Uc(UC_ARCH_X86,UC_MODE_64)
        for address,size in ((0x757d000,0x3000),(0x7550000,0x3000),(0x8000000000,0x6000),
                             (self.STACK,0x10000),(self.IDS,0x20000),(self.VA,0x800000)):
            self.uc.mem_map(address,size)
        blob=Path(__file__).with_name("resource_pool_hook.bin").read_bytes()
        blob=blob.replace(struct.pack("<Q",0x1122334455667788),struct.pack("<Q",self.STATE))
        self.uc.mem_write(self.CODE,blob)
        for address in (self.TID,self.RESERVE,self.RELEASE,self.BATCH):self.uc.mem_write(address,b"\xc3")
        state=State();state.magic=0x314d5047524f5959;state.get_tid=self.TID;state.expected_tid=101655
        state.root=self.ROOT;state.reserve_fn=self.RESERVE;state.release_fn=self.RELEASE;state.batch_fn=self.BATCH
        self.uc.mem_write(self.STATE,bytes(state))
        self.count=1400;self.tid=101655;self.events=[];self.fail_reserve=False;self.map_rc=0;self.map_done=64
        self.unmap_rc=0;self.unmap_done=1;self.change_pool=False
        self.q(self.ROOT+0xae0,self.IDS);self.q(self.ROOT+0xad8,0x21de00000)
        self.u(self.ROOT+0xae8,self.count);self.u(self.ROOT+0xaf0,0x92c0)
        self.q(self.ROOT+0x6f0,self.count*0x20000)
        for off in (0xed4,0xfb4,0x104c):self.u(self.ROOT+off,1)
        self.uc.mem_write(self.IDS,struct.pack("<"+"H"*self.count,*range(self.count)))
        self.uc.hook_add(UC_HOOK_CODE,self.intercept)
    def q(self,address,value):self.uc.mem_write(address,struct.pack("<Q",value))
    def u(self,address,value):self.uc.mem_write(address,struct.pack("<I",value&0xffffffff))
    def readu(self,address):return struct.unpack("<I",self.uc.mem_read(address,4))[0]
    def readq(self,address):return struct.unpack("<Q",self.uc.mem_read(address,8))[0]
    def state(self):return State.from_buffer_copy(bytes(self.uc.mem_read(self.STATE,ctypes.sizeof(State))))
    def intercept(self,uc,address,*_):
        if address==self.EXIT:uc.emu_stop();return
        if address not in (self.TID,self.RESERVE,self.RELEASE,self.BATCH):return
        args=[uc.reg_read(reg) for reg in (UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RCX)]
        if address==self.TID:uc.reg_write(UC_X86_REG_RAX,self.tid)
        elif address==self.RESERVE:
            assert args[:3]==[self.ROOT+0xab0,0x800000,0x20000]
            self.events.append("reserve")
            if self.change_pool:self.u(self.ROOT+0xae8,self.count-1)
            uc.reg_write(UC_X86_REG_RAX,0 if self.fail_reserve else self.VA)
        elif address==self.RELEASE:
            assert args[:2]==[self.ROOT+0xab0,self.VA];self.events.append("release")
        elif address==self.BATCH:
            pointer,count,out,flags=args
            assert flags==0x10
            entry=struct.unpack("<QQQIBBH",uc.mem_read(pointer,32))
            if entry[4]==0:
                self.events.append("map");assert count==64
                assert self.readu(self.ROOT+0xae8)==self.count-64
                for i in range(64):
                    observed=struct.unpack("<QQQIBBH",uc.mem_read(pointer+i*32,32))
                    assert observed==(self.VA+i*0x20000,0x21de00000+(self.count-64+i)*0x20000,0x20000,0xd3,0,0,0)
                self.u(out,self.map_done);uc.reg_write(UC_X86_REG_RAX,self.map_rc&0xffffffffffffffff)
            else:
                self.events.append("unmap");assert count==1 and entry==(self.VA,0,min(self.map_done,64)*0x20000,0,1,0,0)
                self.u(out,self.unmap_done);uc.reg_write(UC_X86_REG_RAX,self.unmap_rc&0xffffffffffffffff)
    def run(self,command=1):
        self.u(self.STATE+State.request.offset,command)
        stack=self.STACK+0xf008;self.q(stack,self.EXIT);self.uc.reg_write(UC_X86_REG_RSP,stack)
        self.uc.emu_start(self.CODE,0,count=2000000)
        assert self.uc.reg_read(UC_X86_REG_RIP)==self.EXIT
        assert self.uc.reg_read(UC_X86_REG_RAX)==self.tid
        return self.state()

class PoolTests(unittest.TestCase):
    def test_deferred_byte_budget_delta_is_preserved_through_round_trip(self):
        machine=Machine();machine.q(machine.ROOT+0x6f0,1403*0x20000)
        state=machine.run()
        self.assertEqual((state.status,state.after_pages,state.owned_pages),(3,1400,0))
        self.assertEqual(machine.readq(machine.ROOT+0x6f0),1403*0x20000)

    def test_cleanup_allows_retirement_budget_credit_while_ids_are_pending(self):
        machine=Machine();machine.run(3)
        machine.q(machine.ROOT+0x6f0,(1336+17)*0x20000)
        state=machine.run(2)
        self.assertEqual((state.status,state.release_before,state.after_pages,state.owned_pages),(3,1336,1400,0))
        self.assertEqual(machine.readq(machine.ROOT+0x6f0),(1400+17)*0x20000)

    def test_cleanup_refuses_budget_overflow_without_returning_owned_ids(self):
        machine=Machine();machine.run(3)
        machine.q(machine.ROOT+0x6f0,0x92c0*0x20000)
        state=machine.run(2)
        self.assertEqual((state.status,state.owned_pages,state.mapped_pages),(4,64,0))
        self.assertNotIn("release",machine.events)

    def test_retained_allocation_stays_owned_across_idle_updates_then_releases(self):
        machine=Machine();state=machine.run(3)
        self.assertEqual(machine.events,["reserve","map"])
        self.assertEqual((state.status,state.owned_pages,state.mapped_pages,state.address),(2,64,64,machine.VA))
        self.assertEqual((state.before_pages,state.after_pages),(1400,1336))
        for _ in range(3):state=machine.run(0)
        self.assertEqual(machine.events,["reserve","map"])
        self.assertEqual(state.address,machine.VA)
        state=machine.run(2)
        self.assertEqual(machine.events,["reserve","map","unmap","release"])
        self.assertEqual((state.status,state.release_before,state.after_pages,state.owned_pages),(3,1336,1400,0))

    def test_reclaim_refuses_ids_that_already_appear_in_free_list(self):
        machine=Machine();machine.run(3)
        machine.uc.mem_write(machine.IDS,struct.pack("<H",1400-64))
        state=machine.run(2)
        self.assertEqual((state.status,state.owned_pages,state.mapped_pages),(4,64,0))
        self.assertNotIn("release",machine.events)

    def test_map_probe_unmap_returns_all_owned_ids_and_virtual_span(self):
        machine=Machine();state=machine.run()
        self.assertEqual(machine.events,["reserve","map","unmap","release"])
        self.assertEqual((state.status,state.probe_ok,state.owned_pages,state.mapped_pages,state.address),(3,1,0,0,0))
        self.assertEqual((state.before_pages,state.after_pages),(1400,1400))
        self.assertEqual(machine.readq(machine.ROOT+0x6f0),1400*0x20000)
        self.assertEqual(bytes(machine.uc.mem_read(machine.IDS,2800)),struct.pack("<"+"H"*1400,*range(1400)))
    def test_wrong_thread_and_nonempty_jobs_never_allocate(self):
        for thread,jobs in ((999,0),(101655,1)):
            machine=Machine();machine.tid=thread;machine.u(machine.ROOT+0xe24,jobs)
            self.assertEqual(machine.run().status,4);self.assertEqual(machine.events,[])
    def test_duplicate_selected_ids_are_refused(self):
        machine=Machine();machine.uc.mem_write(machine.IDS+(1400-63)*2,struct.pack("<H",1400-64))
        self.assertEqual(machine.run().status,4);self.assertEqual(machine.events,[])
    def test_failed_reserve_does_not_consume_physical_pages(self):
        machine=Machine();machine.fail_reserve=True;state=machine.run()
        self.assertEqual(machine.events,["reserve"]);self.assertEqual(state.owned_pages,0)
        self.assertEqual(machine.readu(machine.ROOT+0xae8),1400)
    def test_pool_change_during_reserve_releases_virtual_space_without_mapping(self):
        machine=Machine();machine.change_pool=True;state=machine.run()
        self.assertEqual(machine.events,["reserve","release"]);self.assertEqual((state.status,state.owned_pages),(4,0))
    def test_partial_map_error_unmaps_prefix_and_returns_all_reserved_ids(self):
        machine=Machine();machine.map_rc=-12;machine.map_done=17;state=machine.run()
        self.assertEqual(machine.events,["reserve","map","unmap","release"])
        self.assertEqual((state.status,state.owned_pages,state.mapped_pages,state.address),(4,0,0,0))
        self.assertEqual(state.rc,-12)
    def test_map_failure_before_first_page_returns_ids_without_unmap(self):
        machine=Machine();machine.map_rc=-12;machine.map_done=0;state=machine.run()
        self.assertEqual(machine.events,["reserve","map","release"]);self.assertEqual(state.owned_pages,0)
    def test_unmap_failure_keeps_ownership_then_recovery_releases_once(self):
        machine=Machine();machine.unmap_rc=-1;state=machine.run()
        self.assertEqual((state.status,state.owned_pages,state.mapped_pages,state.address),(4,64,64,machine.VA))
        self.assertNotIn("release",machine.events)
        machine.unmap_rc=0;state=machine.run(2)
        self.assertEqual((state.status,state.owned_pages,state.mapped_pages,state.address),(3,0,0,0))
        self.assertEqual(machine.events.count("release"),1)
    def test_unknown_mapping_count_keeps_pages_and_refuses_unsafe_recovery(self):
        machine=Machine();machine.map_done=-1;state=machine.run()
        self.assertEqual((state.owned_pages,state.mapped_pages),(64,0xffffffff))
        state=machine.run(2);self.assertEqual(state.owned_pages,64)
        self.assertEqual(machine.events,["reserve","map"])
    def test_repeated_allocate_cannot_overwrite_owned_state(self):
        machine=Machine();machine.unmap_rc=-1;machine.run();state=machine.run()
        self.assertEqual((state.address,state.owned_pages),(machine.VA,64))
        self.assertEqual(machine.events.count("reserve"),1)

if __name__=="__main__":unittest.main()

"""Run the actual temporary post-sync trace callback with native wait/TID mocks."""
import ctypes
from pathlib import Path
import struct
import unittest

from unicorn import Uc,UC_ARCH_X86,UC_MODE_64,UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_RAX,UC_X86_REG_RDI,UC_X86_REG_RIP,UC_X86_REG_RSP,
    UC_X86_REG_RBX,UC_X86_REG_RBP,UC_X86_REG_R12,UC_X86_REG_R13,UC_X86_REG_R14,UC_X86_REG_R15)

Q=ctypes.c_uint64
U=ctypes.c_uint32
class State(ctypes.LittleEndianStructure):
    _fields_=[(name,Q) for name in ("magic","sync_fn","get_tid","expected_root","calls","first_tid","last_tid")]
    _fields_ += [(name,U) for name in ("switches","busy","overlaps","bad_context")]
    _fields_ += [("job_counts",U*4),("parent_refs",U*3),("free_pages",U),("nonempty_jobs",U),("unexpected_refs",U)]

class Machine:
    CODE,STATE,ROOT=0x757ee00,0x757fc00,0x7550f20
    SYNC,TID,EXIT,STACK=0x19b0c10,0x8000001000,0x8000002000,0x7000000000
    COUNTS=(0xe24,0xf1c,0xffc,0x1094)
    REFS=(0xed4,0xfb4,0x104c)
    def __init__(self):
        self.uc=Uc(UC_ARCH_X86,UC_MODE_64)
        for address,size in ((0x757e000,0x2000),(0x7550000,0x3000),(0x19b0000,0x2000),
                             (0x8000000000,0x3000),(self.STACK,0x10000)):
            self.uc.mem_map(address,size)
        blob=Path(__file__).with_name("resource_trace_hook.bin").read_bytes()
        blob=blob.replace(struct.pack("<Q",0x1122334455667788),struct.pack("<Q",self.STATE))
        self.uc.mem_write(self.CODE,blob)
        self.uc.mem_write(self.SYNC,b"\xc3"); self.uc.mem_write(self.TID,b"\xc3")
        state=State();state.magic=0x31435254524f5959;state.sync_fn=self.SYNC
        state.get_tid=self.TID;state.expected_root=self.ROOT
        self.uc.mem_write(self.STATE,bytes(state))
        self.events=[];self.tid=101655;self.pending=0;self.parent=1
        self.uc.hook_add(UC_HOOK_CODE,self.intercept)
    def put(self,address,value): self.uc.mem_write(address,struct.pack("<I",value))
    def state(self): return State.from_buffer_copy(bytes(self.uc.mem_read(self.STATE,ctypes.sizeof(State))))
    def intercept(self,uc,address,*_):
        if address==self.EXIT: uc.emu_stop()
        elif address==self.SYNC:
            self.events.append(("sync",uc.reg_read(UC_X86_REG_RDI)))
            if uc.reg_read(UC_X86_REG_RDI)==self.ROOT:
                for off in self.COUNTS:self.put(self.ROOT+off,self.pending)
                for off in self.REFS:self.put(self.ROOT+off,self.parent)
                self.put(self.ROOT+0xae8,1367)
        elif address==self.TID:
            self.events.append(("tid",self.tid));uc.reg_write(UC_X86_REG_RAX,self.tid)
    def run(self,context=None):
        stack=self.STACK+0xf008
        self.uc.mem_write(stack,struct.pack("<Q",self.EXIT))
        self.uc.reg_write(UC_X86_REG_RSP,stack)
        self.uc.reg_write(UC_X86_REG_RDI,self.ROOT if context is None else context)
        self.uc.emu_start(self.CODE,0,count=10000)
        if self.uc.reg_read(UC_X86_REG_RIP)!=self.EXIT:raise AssertionError("callback did not return")
        return self.state()

class TraceTests(unittest.TestCase):
    def test_wait_forwarded_before_observing_empty_jobs(self):
        machine=Machine()
        for off in machine.COUNTS:machine.put(machine.ROOT+off,99)
        state=machine.run()
        self.assertEqual(machine.events,[("sync",machine.ROOT),("tid",101655)])
        self.assertEqual((state.calls,state.first_tid,state.last_tid,state.busy),(1,101655,101655,0))
        self.assertEqual(list(state.job_counts),[0]*4);self.assertEqual(list(state.parent_refs),[1]*3)
        self.assertEqual((state.nonempty_jobs,state.unexpected_refs,state.free_pages),(0,0,1367))
    def test_other_context_is_forwarded_without_reading_it(self):
        machine=Machine();state=machine.run(0xdead0000)
        self.assertEqual(machine.events[0],("sync",0xdead0000))
        self.assertEqual((state.calls,state.bad_context,state.free_pages),(1,1,0))
    def test_thread_switch_is_recorded(self):
        machine=Machine();machine.run();machine.tid=102000
        state=machine.run()
        self.assertEqual((state.calls,state.first_tid,state.last_tid,state.switches),(2,101655,102000,1))
    def test_nonempty_jobs_and_unexpected_parent_references_are_not_hidden(self):
        machine=Machine();machine.pending=2;machine.parent=4;state=machine.run()
        self.assertEqual((state.nonempty_jobs,state.unexpected_refs),(1,1))
    def test_existing_busy_state_records_overlap_and_preserves_depth(self):
        machine=Machine();state=machine.state();state.busy=1
        machine.uc.mem_write(machine.STATE,bytes(state));state=machine.run()
        self.assertEqual((state.overlaps,state.busy,state.calls),(1,1,1))
    def test_callee_saved_registers_preserved(self):
        machine=Machine();registers=(UC_X86_REG_RBX,UC_X86_REG_RBP,UC_X86_REG_R12,UC_X86_REG_R13,UC_X86_REG_R14,UC_X86_REG_R15)
        for i,reg in enumerate(registers):machine.uc.reg_write(reg,0x12340000+i)
        machine.run()
        self.assertEqual([machine.uc.reg_read(reg) for reg in registers],[0x12340000+i for i in range(len(registers))])

if __name__=="__main__":unittest.main()

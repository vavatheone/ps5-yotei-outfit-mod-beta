"""Compiled unbound transform RPC guards/ABI; native FMA body is not mocked as proof.

The host's native transform needs AVX/FMA support beyond Unicorn's implemented
instructions. This fixture substitutes only that leaf to check the RPC glue.
"""
import ctypes
from pathlib import Path
import struct
import unittest

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_XMM0,UC_X86_REG_XMM1
from test_mesh_binding import MeshMachine
from test_resource_pool_hook import State as PoolState


class State(ctypes.LittleEndianStructure):
    _fields_=[(name,ctypes.c_uint64) for name in ("magic","get_tid","expected_tid","address","function","output","manager","binding")]
    _fields_ += [(name,ctypes.c_uint32) for name in ("request","status")]


class Machine(MeshMachine):
    CODE,POOL=0x757ef20,0x757fd00
    def __init__(self):
        super().__init__();self.uc.mem_map(0x757e000,0x2000)
        self.state_address=self.DATA+0x5000
        blob=Path(__file__).with_name("mesh_cpu_hook.bin").read_bytes()
        self.uc.mem_write(self.CODE,blob.replace(struct.pack("<Q",0x1122334455667788),struct.pack("<Q",self.state_address)))
        self.uc.mem_write(self.EXIT+0x300,b"\xb8\x63\x00\x00\x00\xc3")
        self.uc.mem_write(self.EXIT+0x500,b"\xc7\x07\x78\x56\x34\x12\xb8\xef\xbe\xad\xde\xc3")
        state=State();state.magic=0x59594d43;state.get_tid=self.EXIT+0x300;state.expected_tid=99
        state.address=self.DATA;state.function=self.EXIT+0x500;state.output=self.DATA+0x7000
        state.manager=self.DATA+0x8000;state.binding=self.DATA+0x9000
        self.uc.mem_write(self.state_address,bytes(state))
        self.q(self.POOL+PoolState.address.offset,self.DATA)
        self.u(self.POOL+PoolState.owned_pages.offset,64);self.u(self.POOL+PoolState.mapped_pages.offset,64)
        self.native_calls=0;self.uc.hook_add(UC_HOOK_CODE,self.observe)
    def observe(self,uc,address,size,context):
        if address!=self.EXIT+0x500:return
        self.native_calls+=1;state=self.state()
        assert (state.request,state.status)==(1,5)
        assert uc.reg_read(UC_X86_REG_RDI)==state.output
        assert uc.reg_read(UC_X86_REG_RSI)==state.manager
        assert uc.reg_read(UC_X86_REG_RDX)==state.binding
        assert uc.reg_read(UC_X86_REG_XMM0)==uc.reg_read(UC_X86_REG_XMM1)==0
    def state(self):return State.from_buffer_copy(bytes(self.uc.mem_read(self.state_address,ctypes.sizeof(State))))
    def run(self,command=1):
        self.u(self.state_address+State.request.offset,command)
        tid=self.call(self.CODE,0,0)
        return tid,self.state()


class MeshCpuHookTests(unittest.TestCase):
    def test_compiled_rpc_passes_pointer_vector_abi_and_preserves_native_tid(self):
        machine=Machine();tid,state=machine.run()
        self.assertEqual((tid,state.request,state.status,machine.native_calls),(99,0,2,1))
        self.assertEqual(struct.unpack("<I",machine.uc.mem_read(state.output,4))[0],0x12345678)
    def test_idle_rpc_never_enters_transform(self):
        machine=Machine();tid,state=machine.run(0)
        self.assertEqual((tid,state.status,machine.native_calls),(99,0,0))
    def test_wrong_thread_magic_or_mapping_refuses_before_transform(self):
        for changed in ("tid","magic","address","owned","mapped"):
            with self.subTest(changed=changed):
                machine=Machine()
                if changed=="tid":machine.q(machine.state_address+State.expected_tid.offset,100)
                elif changed=="magic":machine.q(machine.state_address,0)
                elif changed=="address":machine.q(machine.POOL+PoolState.address.offset,machine.DATA+0x20000)
                elif changed=="owned":machine.u(machine.POOL+PoolState.owned_pages.offset,63)
                else:machine.u(machine.POOL+PoolState.mapped_pages.offset,63)
                tid,state=machine.run()
                self.assertEqual((tid,state.request,state.status,machine.native_calls),(99,0,4,0))


if __name__=="__main__":unittest.main()

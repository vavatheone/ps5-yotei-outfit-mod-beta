"""Run the assembly trace around native vertex remapping and explicit memcpy.
The underlying fixture documents its software AVX128 moves and memcpy leaf.
"""
import ctypes
from pathlib import Path
import struct
import unittest
from unicorn.x86_const import UC_X86_REG_RAX,UC_X86_REG_RBX
from test_draw_trace import State
from test_vertex_draw_binding import VertexBindingMachine


class VertexSetTraceMachine(VertexBindingMachine):
    CODE=0x757ef20
    TRACE_STATE=VertexBindingMachine.DATA+0x9000
    def __init__(self):
        super().__init__();self.uc.mem_map(0x757e000,0x1000)
        blob=Path(__file__).with_name("vertex_set_trace_hook.bin").read_bytes();marker=struct.pack("<Q",0x1122334455667788)
        assert len(blob)<=224 and blob.count(marker)==1
        self.uc.mem_write(self.CODE,blob.replace(marker,struct.pack("<Q",self.TRACE_STATE)))
        state=State();state.magic=0x3143525444575959;state.original=self.COPY
        state.source_shader=struct.unpack_from("<Q",self.descriptors[0])[0];self.uc.mem_write(self.TRACE_STATE,bytes(state))
        site=0x400000+0x13db5e8;assert bytes(self.uc.mem_read(site,5))==bytes.fromhex("e873c44000")
        self.uc.mem_write(site,b"\xe8"+struct.pack("<i",self.CODE-site-5))
    def trace(self):return State.from_buffer_copy(bytes(self.uc.mem_read(self.TRACE_STATE,ctypes.sizeof(State))))


class VertexSetTraceTests(unittest.TestCase):
    def test_full_position_descriptor_matches_native_destination(self):
        machine=VertexSetTraceMachine();machine.bind();state=machine.trace();row=state.rows[0]
        first,second=struct.unpack("<QQ",machine.descriptors[0])
        self.assertEqual((state.total,state.donor_hits,state.sampled,state.busy),(1,1,1,0))
        self.assertEqual((row.entry,row.definition,row.shader,row.key,row.effect,row.actor_index,row.context),
                         (machine.OUTPUT,second,first,first,80,16,second))
        self.assertEqual(machine.copies,[(machine.OUTPUT,b"".join(machine.descriptors[:5]))])
    def test_nonprivate_first_descriptor_is_forwarded_without_sampling(self):
        machine=VertexSetTraceMachine();machine.uc.mem_write(machine.REMAP,b"\x01");machine.bind()
        state=machine.trace();self.assertEqual((state.total,state.donor_hits,state.busy),(1,0,0))
        self.assertEqual(machine.copies[0][1][:16],machine.descriptors[1])
    def test_zero_count_never_enters_copy_trace(self):
        machine=VertexSetTraceMachine();machine.u(machine.stage+0x40,0);machine.bind()
        self.assertEqual(machine.trace().total,0)
    def test_active_descriptor_count_and_copy_size_are_recorded_separately(self):
        machine=VertexSetTraceMachine();machine.u(machine.stage+0x40,2);machine.bind()
        row=machine.trace().rows[0];self.assertEqual((row.effect,row.actor_index),(32,2))
    def test_native_memcpy_return_and_callee_saved_register_are_preserved(self):
        machine=VertexSetTraceMachine()
        machine.uc.mem_write(machine.OUTPUT,b"A"*16);machine.uc.mem_write(machine.DESCRIPTORS,machine.descriptors[0])
        machine.uc.reg_write(UC_X86_REG_RBX,machine.stage)
        machine.call(machine.CODE,machine.OUTPUT,machine.DESCRIPTORS,16)
        self.assertEqual(machine.uc.reg_read(UC_X86_REG_RAX),machine.OUTPUT)
        self.assertEqual(machine.uc.reg_read(UC_X86_REG_RBX),machine.stage)
    def test_bounded_samples_preserve_adjacent_owned_state(self):
        machine=VertexSetTraceMachine();sentinel=machine.TRACE_STATE+ctypes.sizeof(State)
        machine.uc.mem_write(sentinel,b"vertex-end")
        for _ in range(80):machine.bind()
        state=machine.trace();self.assertEqual((state.total,state.sampled,state.busy),(80,80,0))
        self.assertEqual(machine.uc.mem_read(sentinel,10),b"vertex-end")


if __name__=="__main__":unittest.main()

"""Exercise assembly matrix tracing with a controlled native-call stand-in.

These tests validate forwarding, camera-register preservation and exact bounded
matrix capture. They do not simulate c53d80's transform arithmetic or rendering.
"""
import ctypes
from pathlib import Path
import struct
import unittest
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_RAX,UC_X86_REG_RBX,UC_X86_REG_RDI,UC_X86_REG_RSI,
    UC_X86_REG_RDX,UC_X86_REG_XMM0,UC_X86_REG_XMM1)
from test_mesh_binding import MeshMachine
from test_draw_trace import State


class TransformTraceMachine(MeshMachine):
    CODE=0x757ef20
    STATE=MeshMachine.DATA+0x9000
    PRIVATE=MeshMachine.DATA+0x4000
    ENTRY=MeshMachine.DATA+0x1000
    OUTPUT=MeshMachine.DATA+0x8000
    ORIGINAL=MeshMachine.EXIT+0x100
    MATRIX=struct.pack("<16f",21.5,0,0,0,0,21.5,0,0,0,0,21.5,0,12,34,56,1)
    DEQUANT=struct.pack("<4f",4.7,0.02,128.7,21.5)
    def __init__(self):
        super().__init__();self.uc.mem_map(0x757e000,0x1000)
        blob=Path(__file__).with_name("transform_trace_hook.bin").read_bytes();marker=struct.pack("<Q",0x1122334455667788)
        assert len(blob)<=224 and blob.count(marker)==1
        self.uc.mem_write(self.CODE,blob.replace(marker,struct.pack("<Q",self.STATE)))
        self.uc.mem_write(self.ORIGINAL,b"\xc3")
        state=State();state.magic=0x3143525444575959;state.original=self.ORIGINAL;state.source_shader=self.PRIVATE
        self.uc.mem_write(self.STATE,bytes(state))
        for lod in range(6):self.uc.mem_write(self.PRIVATE+lod*512+0x38,self.DEQUANT)
        self.native_calls=[];self.uc.hook_add(UC_HOOK_CODE,self.native)
    def native(self,uc,address,size,context):
        if address==self.ORIGINAL:
            output=uc.reg_read(UC_X86_REG_RDI)
            self.native_calls.append(tuple(uc.reg_read(reg) for reg in (
                UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_XMM0,UC_X86_REG_XMM1)))
            uc.mem_write(output,self.MATRIX);uc.reg_write(UC_X86_REG_RAX,output)
    def trace(self):return State.from_buffer_copy(bytes(self.uc.mem_read(self.STATE,ctypes.sizeof(State))))
    def run(self,lod=0,mesh=None):
        self.q(self.ENTRY,self.PRIVATE+lod*512 if mesh is None else mesh)
        self.call(self.CODE,self.OUTPUT,self.DATA+0x2000,self.ENTRY)


class TransformTraceTests(unittest.TestCase):
    def test_exact_dequant_and_full_matrix_capture_for_all_six_private_lods(self):
        machine=TransformTraceMachine()
        for lod in range(6):machine.run(lod)
        state=machine.trace();self.assertEqual((state.total,state.donor_hits,state.sampled,state.busy),(6,6,12,0))
        raw=bytes(state.rows)
        for lod in range(6):
            record=raw[lod*96:(lod+1)*96]
            self.assertEqual(struct.unpack_from("<QQ",record),(machine.PRIVATE+lod*512,machine.ENTRY))
            self.assertEqual(record[16:32],machine.DEQUANT);self.assertEqual(record[32:96],machine.MATRIX)
    def test_nonowned_or_misaligned_meshes_are_not_sampled(self):
        machine=TransformTraceMachine()
        for mesh in (machine.PRIVATE-512,machine.PRIVATE+1,machine.PRIVATE+3072):machine.run(mesh=mesh)
        state=machine.trace();self.assertEqual((state.total,state.donor_hits,state.sampled,state.busy),(3,0,0,0))
    def test_camera_inputs_and_native_return_are_preserved(self):
        machine=TransformTraceMachine();machine.uc.reg_write(UC_X86_REG_XMM0,0x12345678);machine.uc.reg_write(UC_X86_REG_XMM1,0xabcdef01)
        machine.uc.reg_write(UC_X86_REG_RBX,0x55667788);machine.run()
        self.assertEqual(machine.native_calls[0],(machine.OUTPUT,machine.DATA+0x2000,machine.ENTRY,0x12345678,0xabcdef01))
        self.assertEqual(machine.uc.reg_read(UC_X86_REG_RAX),machine.OUTPUT)
        self.assertEqual(machine.uc.reg_read(UC_X86_REG_RBX),0x55667788)
    def test_two_row_reservations_do_not_overrun_owned_state(self):
        machine=TransformTraceMachine();sentinel=machine.STATE+ctypes.sizeof(State);machine.uc.mem_write(sentinel,b"matrix-end")
        for _ in range(80):machine.run()
        state=machine.trace();self.assertEqual((state.sampled,state.donor_hits,state.busy),(160,80,0))
        self.assertEqual(machine.uc.mem_read(sentinel,10),b"matrix-end")


if __name__=="__main__":unittest.main()

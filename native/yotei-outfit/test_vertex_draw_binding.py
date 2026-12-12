"""Execute native13db4d0 vertex descriptor remapping and count selection.

The memcpy leaf uses explicit copy semantics. Unsupported AVX128 moves are
byte-guarded in the hook. Native ordinal/default selection and bounds branches
execute title bytes. Synthetic shader storage does not prove GPU execution.
"""
from pathlib import Path
import struct
import unittest
from unicorn import UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_RAX,UC_X86_REG_RCX,UC_X86_REG_R8,UC_X86_REG_R9,
    UC_X86_REG_R10,UC_X86_REG_R11,UC_X86_REG_RBP,UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RIP)
from test_mesh_binding import MeshMachine
from gear_kinds import Image


class VertexBindingMachine(MeshMachine):
    BIND=0x400000+0x13db4d0
    COPY=0x400000+0x17e7a60
    EFFECT,FX,META,CONTEXT,DESCRIPTORS,SEMANTICS,REMAP,OUTPUT=(MeshMachine.DATA+i for i in (0x1000,0x2000,0x3000,0x4000,0x6000,0x7000,0x7100,0x8000))
    DEFAULT=0x400000+0x13db55a+0x3cba9a6
    def __init__(self):
        super().__init__();image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        self.uc.mem_map(self.BIND&~0xfff,0x1000)
        self.uc.mem_write(self.BIND,image.read(0x13db4d0,0x13db60b-0x13db4d0))
        self.uc.mem_map(self.COPY&~0xfff,0x1000);self.uc.mem_write(self.COPY,b"\xc3")
        self.uc.mem_map(self.DEFAULT&~0xfff,0x1000);self.uc.mem_write(self.DEFAULT,b"native-default!!")
        self.q(self.EFFECT+0x10,self.META);self.q(self.META+0x78,self.SEMANTICS)
        self.q(self.FX+0xa8,self.REMAP)
        self.descriptors=[bytes((i*19+j)&255 for j in range(16)) for i in range(7)]
        self.uc.mem_write(self.DESCRIPTORS,b"".join(self.descriptors))
        self.uc.mem_write(self.SEMANTICS,bytes([0,32,1,18,4]))
        for semantic,ordinal in zip((0,32,1,18,4),(0,1,2,3,4)):
            self.uc.mem_write(self.REMAP+semantic,bytes([ordinal]))
        self.u(self.META+0x80,5)
        # Native selects stage=2, base=context+38+2*70.
        self.stage=self.CONTEXT+0x38+2*0x70
        self.q(self.stage+0x20,self.OUTPUT);self.u(self.stage+0x40,16)
        self.uc.mem_write(self.stage+0x68,b"\x05")
        self.copies=[];self.uc.hook_add(UC_HOOK_CODE,self.observe)
    def observe(self,uc,address,size,context):
        offset=address-0x400000;rbp=uc.reg_read(UC_X86_REG_RBP)
        moves={0x13db52f:(bytes.fromhex("c48178100411"),uc.reg_read(UC_X86_REG_R9)+uc.reg_read(UC_X86_REG_R10),None),
               0x13db535:(bytes.fromhex("c4a17811841ddcfeffff"),None,rbp+uc.reg_read(UC_X86_REG_R11)-0x124),
               0x13db552:(bytes.fromhex("c5f81005a6a9cb03"),self.DEFAULT,None),
               0x13db56a:(bytes.fromhex("c4a178118415dcfeffff"),None,rbp+uc.reg_read(UC_X86_REG_R10)-0x124)}
        if offset in moves:
            expected,source,destination=moves[offset]
            assert bytes(uc.mem_read(address,len(expected)))==expected
            if source is not None:self.vector=bytes(uc.mem_read(source,16))
            else:uc.mem_write(destination,self.vector)
            uc.reg_write(UC_X86_REG_RIP,address+len(expected));return
        if address==self.COPY:
            destination=uc.reg_read(UC_X86_REG_RDI);source=uc.reg_read(UC_X86_REG_RSI);count=uc.reg_read(UC_X86_REG_RDX)
            data=bytes(uc.mem_read(source,count));uc.mem_write(destination,data)
            self.copies.append((destination,data));uc.reg_write(UC_X86_REG_RAX,destination)
    def bind(self):
        self.uc.reg_write(UC_X86_REG_RCX,2);self.uc.reg_write(UC_X86_REG_R8,7);self.uc.reg_write(UC_X86_REG_R9,self.DESCRIPTORS)
        self.call(self.BIND,self.EFFECT,self.CONTEXT,self.FX)
        return self.copies


class VertexDrawBindingTests(unittest.TestCase):
    def test_captured_main_shader_plan_copies_first_five_mesh_descriptors(self):
        machine=VertexBindingMachine();self.assertEqual(machine.bind(),[(machine.OUTPUT,b"".join(machine.descriptors[:5]))])
    def test_semantic_remap_controls_order(self):
        machine=VertexBindingMachine();machine.uc.mem_write(machine.REMAP,bytes([4]))
        expected=[machine.descriptors[i] for i in (4,1,2,3,4)]
        self.assertEqual(machine.bind(),[(machine.OUTPUT,b"".join(expected))])
    def test_missing_semantic_uses_native_default(self):
        machine=VertexBindingMachine();machine.uc.mem_write(machine.SEMANTICS,b"\xff")
        self.assertEqual(machine.bind(),[(machine.OUTPUT,b"native-default!!"+b"".join(machine.descriptors[1:5]))])
    def test_zero_active_shader_descriptor_count_suppresses_copy(self):
        machine=VertexBindingMachine();machine.u(machine.stage+0x40,0);self.assertEqual(machine.bind(),[])
    def test_active_count_clamps_copied_descriptor_count(self):
        machine=VertexBindingMachine();machine.u(machine.stage+0x40,2)
        self.assertEqual(machine.bind(),[(machine.OUTPUT,b"".join(machine.descriptors[:2]))])


if __name__=="__main__":unittest.main()

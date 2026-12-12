"""Execute title texture binder13da860, intercepting only the GPU setter leaf.

This establishes descriptor selection/forwarding, not GPU sampling or pixels.
Unicorn lacks the two AVX256 moves: their exact byte-guarded copy semantics are
implemented in the instruction hook. Selection, branches and stage iteration
execute the original title instructions; the GPU setter leaf is intercepted.
"""
from pathlib import Path
import struct
import unittest

from unicorn import UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_RAX,UC_X86_REG_RCX,UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RBP,UC_X86_REG_RIP
from gear_kinds import Image
from test_mesh_binding import MeshMachine


class TextureBindingMachine(MeshMachine):
    BIND=0x400000+0x13da860
    SET=0x400000+0x1727010
    SHADER=MeshMachine.DATA+0x1000
    RECORDS=MeshMachine.DATA+0x2000
    PLAN=MeshMachine.DATA+0x3000
    STATE=MeshMachine.DATA+0x4000
    SRDS=MeshMachine.DATA+0x6000
    def __init__(self):
        super().__init__()
        image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        self.uc.mem_map(self.BIND&~0xfff,0x1000)
        self.uc.mem_write(self.BIND,image.read(0x13da860,0x165))
        self.uc.mem_map(self.SET&~0xfff,0x1000);self.uc.mem_write(self.SET,b"\xc3")
        self.q(self.SHADER+0x30,self.RECORDS)
        # Zero references reproduce external slots. The binder must not use
        # them as global texture indices to fetch these descriptors.
        self.q(self.SHADER+0x70,self.DATA+0x7000)
        self.descriptors=[];self.calls=[]
        for i in range(3):
            raw=bytes((17+i*51+j)%256 for j in range(32))
            self.descriptors.append(raw);self.uc.mem_write(self.SRDS+i*32,raw)
            self.q(self.RECORDS+i*32+8,self.SRDS+i*32)
        self.uc.hook_add(UC_HOOK_CODE,self.observe)
    def observe(self,uc,address,size,context):
        if address==0x400000+0x13da8db:
            assert bytes(uc.mem_read(address,4))==bytes.fromhex("c5fc1002")
            self.avx0=bytes(uc.mem_read(uc.reg_read(UC_X86_REG_RDX),32))
            uc.reg_write(UC_X86_REG_RIP,address+4);return
        if address==0x400000+0x13da8df:
            assert bytes(uc.mem_read(address,5))==bytes.fromhex("c5fc1145b0")
            uc.mem_write(uc.reg_read(UC_X86_REG_RBP)-0x50,self.avx0)
            uc.reg_write(UC_X86_REG_RIP,address+5);return
        if address==self.SET:
            self.calls.append((uc.reg_read(UC_X86_REG_RDI),uc.reg_read(UC_X86_REG_RSI),
                               uc.reg_read(UC_X86_REG_RDX),bytes(uc.mem_read(uc.reg_read(UC_X86_REG_RCX),32))))
    def bind(self,rows):
        plan=bytes([len(rows),0])+b"".join(struct.pack("<HH",destination,source) for destination,source in rows)
        self.uc.mem_write(self.PLAN,plan);self.uc.reg_write(UC_X86_REG_RCX,self.PLAN)
        self.call(self.BIND,0,self.STATE,self.SHADER)
        return self.calls


class MaterialDrawBindingTests(unittest.TestCase):
    def test_zero_texture_references_forward_each_private_record_srd(self):
        machine=TextureBindingMachine();calls=machine.bind([(0x101,0),(0x102,1),(0x103,2)])
        self.assertEqual(calls,[(machine.STATE+0x38,i+1,1,machine.descriptors[i]) for i in range(3)])
    def test_compiled_plan_selects_record_ordinal_not_record_key(self):
        machine=TextureBindingMachine();machine.q(machine.RECORDS,0x594f545458000000)
        calls=machine.bind([(0x207,2),(0x209,0)])
        self.assertEqual(calls,[(machine.STATE+0x38+0x70,7,1,machine.descriptors[2]),
                                (machine.STATE+0x38+0x70,9,1,machine.descriptors[0])])
    def test_stage_mask_forwards_same_srd_to_multiple_shader_stages(self):
        machine=TextureBindingMachine();calls=machine.bind([(0x505,1)])
        self.assertEqual(calls,[(machine.STATE+0x38,5,1,machine.descriptors[1]),
                                (machine.STATE+0x38+2*0x70,5,1,machine.descriptors[1])])
    def test_zero_stage_mask_does_not_submit_descriptor(self):
        machine=TextureBindingMachine();self.assertEqual(machine.bind([(0x007,0)]),[])
    def test_empty_plan_does_not_dereference_material_records(self):
        machine=TextureBindingMachine();machine.q(machine.SHADER+0x30,0)
        self.assertEqual(machine.bind([]),[])


class NativeSetterMachine(TextureBindingMachine):
    """Also execute1727010 with preallocated synthetic shader user-data areas.

    Two additional AVX moves have explicit copy semantics below. No setter,
    slot-selection or descriptor-forwarding branch is replaced with a result.
    GPU program register maps and storage remain synthetic, not live evidence.
    """
    def __init__(self):
        super().__init__()
        image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        self.uc.mem_write(self.SET,image.read(0x1727010,0x1727125-0x1727010))
        self.uc.mem_map(self.DATA+0x10000,0x8000)
        for stage in range(8):
            base=self.STATE+0x38+stage*0x70
            metadata=self.DATA+0x10000+stage*0x1000
            self.q(base+8,metadata);self.q(base+0x10,metadata+0x200);self.q(base+0x18,metadata+0x800)
            self.q(metadata+8,metadata+0x100)
            self.uc.mem_write(metadata+0x2e,struct.pack("<H",16))
            self.uc.mem_write(metadata+0x100,struct.pack("<16H",*(i*8 for i in range(16))))
            self.uc.mem_write(base+0x68,b"\x03")
    def observe(self,uc,address,size,context):
        if address==self.SET+0x5d:
            assert bytes(uc.mem_read(address,4))==bytes.fromhex("c5fc1001")
            self.setter_avx0=bytes(uc.mem_read(uc.reg_read(UC_X86_REG_RCX),32))
            uc.reg_write(UC_X86_REG_RIP,address+4);return
        if address==self.SET+0x61:
            assert bytes(uc.mem_read(address,4))==bytes.fromhex("c5fc1100")
            uc.mem_write(uc.reg_read(UC_X86_REG_RAX),self.setter_avx0)
            uc.reg_write(UC_X86_REG_RIP,address+4);return
        super().observe(uc,address,size,context)
    def output(self,stage,register):
        metadata=self.DATA+0x10000+stage*0x1000;offset=register*8
        address=metadata+0x200+offset*4 if offset<32 else metadata+0x800+offset*4-0x80
        return bytes(self.uc.mem_read(address,32))


class NativeSetterTests(unittest.TestCase):
    def test_alpha_ordinal8_forwards_private_bc4_and_can_restore_donor_pointer(self):
        machine=NativeSetterMachine()
        alpha=struct.pack("<8I",0xb49a3700,0xcaf00000,0x00ffc0ff,0x905a0324,0,0x7000a0,0,0)
        address=machine.SRDS+8*32
        machine.uc.mem_write(address,alpha);machine.q(machine.RECORDS+8*32+8,address)
        machine.bind([(0x200,8)]);self.assertEqual(machine.output(1,0),alpha)
        machine.q(machine.RECORDS+8*32+8,machine.SRDS)
        machine.bind([(0x200,8)]);self.assertEqual(machine.output(1,0),machine.descriptors[0])
    def test_private_srd_bytes_reach_native_shader_userdata_with_zero_indices(self):
        machine=NativeSetterMachine();machine.bind([(0x200,0),(0x201,1),(0x207,2)])
        self.assertEqual(machine.output(1,0),machine.descriptors[0])
        self.assertEqual(machine.output(1,1),machine.descriptors[1])
        self.assertEqual(machine.output(1,7),machine.descriptors[2])
        self.assertEqual(machine.output(0,0),bytes(32))
    def test_hardware_program_unused_slot_skips_copy(self):
        machine=NativeSetterMachine();metadata=machine.DATA+0x11000
        machine.uc.mem_write(metadata+0x100,struct.pack("<H",0x7fff))
        machine.bind([(0x200,0)])
        self.assertEqual(machine.output(1,0),bytes(32))


if __name__=="__main__":unittest.main()

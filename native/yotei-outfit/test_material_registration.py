"""Run the compiled material controller and actual supported-title register/unregister code.

Within material registration, CPU-job synchronization and the bank-ID pop are
mocked. The surrounding pool fixture uses its existing kernel I/O/allocation
mocks. No rendering or PS5 cache behavior is inferred from this test.
"""
import ctypes
from pathlib import Path
import struct
import unittest

from unicorn.x86_const import UC_X86_REG_RAX,UC_X86_REG_RDI
from test_resource_pool_hook import Machine,Material
from gear_kinds import Image


class MaterialMachine(Machine):
    REG,UNREG,SYNC,POP=tuple(0x400000+address for address in (0x15b0790,0x15b0d10,0x15b0c10,0x15a6e60))
    FX,HERO,MESHSET,SOURCE_MESH,SOURCE_SHADER=tuple(0x1000300000+i*0x2000 for i in range(5))
    TABLE,BANK_IDS=0x1000400000,0x1000310000
    BANK=1
    def __init__(self):
        super().__init__()
        image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        self.uc.mem_map(0x19b0000,0x2000)
        self.uc.mem_map(0x19a6000,0x1000)
        self.uc.mem_map(0x2279000,0x1000)
        self.uc.mem_map(0x57c4000,0x1000)
        self.uc.mem_map(self.FX,0x20000)
        self.uc.mem_map(self.TABLE,0x100000)
        self.uc.mem_write(self.REG,image.read(0x15b0790,0x15b0d84-0x15b0790))
        self.original_unreg=image.read(0x15b0d10,0x74)
        self.uc.mem_write(self.SYNC,b"\xc3");self.uc.mem_write(self.POP,b"\xc3")
        self.q(0x22793a0,0x8000000080);self.q(0x8000000080,0x12345678)
        sentinel_address=0x400000+0x6e4cf78
        self.uc.mem_map(sentinel_address&~0xfff,0x1000);self.u(sentinel_address,0xffff)
        self.q(0x57c4308,self.HERO);self.q(self.HERO+0x480,self.MESHSET)
        self.q(self.SOURCE_MESH+0x10,self.SOURCE_SHADER);self.q(self.SOURCE_SHADER+0x28,self.FX)
        self.uc.mem_write(self.SOURCE_SHADER+0x88,struct.pack("<H",0x4006))
        self.uc.mem_write(self.FX+0x1c,b"\x01");self.q(self.FX+0xb8,self.FX+0x1000)
        for i in range(9):self.uc.mem_write(self.FX+0x1000+i*16+8,b"\xff")
        self.bank=self.ROOT+0x7d0+self.BANK*32
        self.q(self.bank,self.BANK_IDS);self.u(self.bank+0x18,16);self.u(self.bank+0x1c,15)
        self.uc.mem_write(self.BANK_IDS+30,struct.pack("<H",7))
        self.q(self.ROOT+0x118,self.TABLE);self.u(self.ROOT+0x120,0x5000);self.u(self.ROOT+0x128,0x5000)
        self.run(3)
        shader=self.VA+0x600000;self.shader=shader
        self.q(shader+0x28,self.FX);self.q(shader+0x30,shader+0x100);self.u(shader+0x38,9)
        self.q(shader+0x70,shader+0x300);self.u(shader+0x78,9);self.uc.mem_write(shader+0x88,b"\xff\xff")
        for i in range(9):self.q(shader+0x100+i*32+0x10,shader+0x400+(i%5)*0x50)
        state=self.state();m=state.material
        m.register_fn=self.REG;m.unregister_fn=self.UNREG;m.hero=self.HERO;m.mesh_set=self.MESHSET
        m.source_mesh=self.SOURCE_MESH;m.source_shader=self.SOURCE_SHADER;m.source_fx=self.FX
        m.bank=1;m.count=9;m.source_handle=0x4006;m.sentinel=0xffff
        self.uc.mem_write(self.STATE,bytes(state));self.events=[]
    def intercept(self,uc,address,*args):
        if address==self.SYNC:
            self.events.append("sync");return
        if address==self.POP:
            assert uc.reg_read(UC_X86_REG_RDI)==self.bank
            count=self.readu(self.bank+0x18);assert count
            self.u(self.bank+0x18,count-1);self.u(self.bank+0x1c,min(self.readu(self.bank+0x1c),count-1))
            uc.reg_write(UC_X86_REG_RAX,self.BANK_IDS+(count-1)*2);return
        if address==self.REG:self.events.append("register")
        if address==self.UNREG:self.events.append("unregister")
        super().intercept(uc,address,*args)


class MaterialTests(unittest.TestCase):
    def test_actual_native_registration_and_unregistration_with_external_textures(self):
        machine=MaterialMachine();state=machine.run(4);m=state.material
        self.assertEqual((m.status,m.verified,m.registered,m.handle,m.bank_before,m.bank_after),(3,1,0,0x4007,16,16))
        self.assertEqual(machine.events,["register","sync","unregister","sync"])
        self.assertEqual(bytes(machine.uc.mem_read(machine.TABLE+0x4007*16,16)),bytes(16))
        self.assertEqual(bytes(machine.uc.mem_read(machine.SOURCE_SHADER+0x88,2)),b"\x06\x40")
        for i in range(3):self.assertEqual(machine.readq(machine.shader+0x100+i*32+8),machine.shader+0x400+i*0x50+0x18)
        self.assertEqual(machine.run(2).owned_pages,0)
    def test_changed_hero_prevents_native_registration(self):
        machine=MaterialMachine();machine.q(0x57c4308,0);state=machine.run(4)
        self.assertEqual((state.material.status,state.material.registered),(4,0));self.assertEqual(machine.events,[])
    def test_existing_slot_is_never_overwritten(self):
        machine=MaterialMachine();machine.q(machine.TABLE+0x4007*16,123);state=machine.run(4)
        self.assertEqual(state.material.status,4);self.assertEqual(machine.events,[])
    def test_failed_unregister_retains_mapping_until_matching_cleanup(self):
        machine=MaterialMachine();machine.uc.mem_write(machine.UNREG,b"\xc3");state=machine.run(4)
        self.assertEqual((state.material.status,state.material.registered),(4,1))
        state=machine.run(2);self.assertEqual((state.status,state.owned_pages,state.mapped_pages),(4,64,64))
        machine.uc.mem_write(machine.UNREG,machine.original_unreg)
        machine.uc.ctl_remove_cache(machine.UNREG,machine.UNREG+len(machine.original_unreg))
        machine.q(0x57c4308,0)
        state=machine.run(5);self.assertEqual((state.material.status,state.material.registered),(3,0))
        self.assertEqual(machine.run(2).owned_pages,0)
    def test_empty_bank_is_refused_without_refill_or_registration(self):
        machine=MaterialMachine();machine.u(machine.bank+0x18,0);state=machine.run(4)
        self.assertEqual(state.material.status,4);self.assertEqual(machine.events,[])

if __name__=="__main__":unittest.main()

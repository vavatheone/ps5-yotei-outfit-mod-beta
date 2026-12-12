"""Execute native mesh relocation and GPU buffer descriptor construction offline.

These tests model neither renderer submission nor geometry-instance attachment.
Unlike a byte-pattern assertion, they execute the title's actual instructions.
"""
from pathlib import Path
import struct
import sys
import unittest

from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_HOOK_CODE
from unicorn.x86_const import UC_X86_REG_RAX, UC_X86_REG_RDI, UC_X86_REG_RSI, UC_X86_REG_RDX, UC_X86_REG_RSP, UC_X86_REG_RIP
from unicorn.x86_const import UC_X86_REG_FS_BASE
from unicorn.x86_const import UC_X86_REG_R13,UC_X86_REG_RBP

from gear_kinds import Image
sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
from prepare_yotei_private_mesh import build, relocate, PAYLOAD_OFFSET, RECORD_BYTES, SHADER_OFFSET


class MeshMachine:
    RELOCATE = 0x400000+0x15a85a0
    BUFFER = 0x400000+0x1728140
    MESH_DESCRIPTORS = 0x400000+0xddad00
    DATA, STACK, EXIT = 0x1000000000, 0x2000000000, 0x3000000000
    MESH, ATTRS, DESCS, RESOURCE, ROW = tuple(0x1000000000+i*0x1000 for i in range(5))
    def __init__(self):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_64)
        image = Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        for address, size in ((self.DATA, 0x10000), (self.STACK, 0x10000), (self.EXIT, 0x1000)):
            self.uc.mem_map(address, size)
        for address in (0x15a8000, 0x1728000, 0x1731000, 0x1bab000, 0xdda000):
            self.uc.mem_map(0x400000+address, 0x1000)
            self.uc.mem_write(0x400000+address, image.read(address, 0x1000))
        self.uc.mem_map(0x2279000, 0x1000)
        self.q(0x22793a0, self.DATA+0x100);self.q(self.DATA+0x100, 0x12345678)
        self.uc.hook_add(UC_HOOK_CODE, self.stop)
    def stop(self, uc, address, size, context):
        if address == self.EXIT: uc.emu_stop()
    def q(self, address, value):self.uc.mem_write(address, struct.pack("<Q", value))
    def u(self, address, value):self.uc.mem_write(address, struct.pack("<I", value))
    def readq(self, address):return struct.unpack("<Q", self.uc.mem_read(address, 8))[0]
    def call(self, function, first, second, third=0):
        self.q(self.STACK+0xf008, self.EXIT)
        self.uc.reg_write(UC_X86_REG_RSP, self.STACK+0xf008)
        self.uc.reg_write(UC_X86_REG_RDI, first);self.uc.reg_write(UC_X86_REG_RSI, second)
        self.uc.reg_write(UC_X86_REG_RDX,third)
        self.uc.emu_start(function, self.EXIT, count=100000)
        assert self.uc.reg_read(UC_X86_REG_RIP) == self.EXIT
        return self.uc.reg_read(UC_X86_REG_RAX)&0xffffffff
    def buffer(self, pointer, count, fmt, swizzle, stride, alignment):
        arguments=struct.pack("<Q4IQIB3x", pointer, count, fmt, swizzle, stride, alignment, 0, 0)
        self.uc.mem_write(self.RESOURCE, arguments)
        rc=self.call(self.BUFFER, self.DESCS, self.RESOURCE)
        return rc, bytes(self.uc.mem_read(self.DESCS, 16))
    def relocation(self, key=123, resident=True, offsets=(0x1000, 0x1006)):
        self.q(self.MESH+0x50, key);self.q(self.MESH+0x60, self.ATTRS);self.q(self.MESH+0x68, self.DESCS)
        self.uc.mem_write(self.MESH+0x70, struct.pack("<H", len(offsets)))
        self.uc.mem_write(self.MESH+0x7c, bytes([len(offsets)]))
        self.q(self.RESOURCE+0x10, 0xb499f20000);self.q(self.RESOURCE+0x50, self.ROW)
        self.u(self.RESOURCE+0x58, int(resident))
        self.q(self.ROW, key);self.u(self.ROW+8, 0x8000);self.u(self.ROW+0x60, len(offsets))
        for i, offset in enumerate(offsets):
            self.u(self.ROW+0x10+i*4, offset&0xffffffff)
            self.uc.mem_write(self.ATTRS+i*24, struct.pack("<Q4I", 0x9000123400+i*6, 66, 940, 8, 1659))
            self.uc.mem_write(self.DESCS+i*16, struct.pack("<4I", 0x123400+i*6, 0x80090, 1659, 0x423ac))
        self.u(self.ROW+0x64, 0xffffffff);self.u(self.ROW+0x68, 0xffffffff)
        self.call(self.RELOCATE, self.MESH, self.RESOURCE)


class MeshBindingTests(unittest.TestCase):
    def test_native_buffer_builder_matches_captured_seven_attribute_descriptors(self):
        rows=((0x9039765904,66,940,8,4,0x423ac), (0x903976590a,13,516,8,2,0xd204),
              (0x9039771664,51,940,8,4,0x333ac), (0x9039771668,51,940,8,4,0x333ac),
              (0x903977d3c4,23,556,4,4,0x1722c), (0x9039783274,70,4012,8,4,0x46fac),
              (0x903978efd4,56,4012,4,4,0x38fac))
        machine=MeshMachine()
        for pointer, fmt, swizzle, stride, alignment, word3 in rows:
            with self.subTest(fmt=fmt, pointer=hex(pointer)):
                rc, raw=machine.buffer(pointer,6060,fmt,swizzle,stride,alignment)
                self.assertEqual(rc,0)
                self.assertEqual(struct.unpack("<4I",raw),(pointer&0xffffffff,(pointer>>32)|(stride<<16),6060,word3))
    def test_native_builder_accepts_imported_mapping_and_vertex_count(self):
        machine=MeshMachine();rc,raw=machine.buffer(0xb499f21000,1659,66,940,8,4)
        self.assertEqual(rc,0)
        self.assertEqual(struct.unpack("<4I",raw),(0x99f21000,0x800b4,1659,0x423ac))
    def test_native_builder_refuses_misaligned_buffer(self):
        machine=MeshMachine();rc,_=machine.buffer(0xb499f21001,1659,66,940,8,4)
        self.assertNotEqual(rc,0)
    def test_native_relocation_updates_cpu_attributes_and_gpu_addresses_together(self):
        machine=MeshMachine();machine.relocation()
        self.assertEqual(machine.readq(machine.MESH+0x58),0xb499f28000)
        for i,offset in enumerate((0x1000,0x1006)):
            self.assertEqual(machine.readq(machine.ATTRS+i*24),0xb499f20000+offset)
            words=struct.unpack("<4I",machine.uc.mem_read(machine.DESCS+i*16,16))
            self.assertEqual(words,((0xb499f20000+offset)&0xffffffff,0x800b4,1659,0x423ac))
    def test_negative_attribute_offset_preserves_existing_pointer(self):
        machine=MeshMachine();machine.relocation(offsets=(0xffffffff,))
        self.assertEqual(machine.readq(machine.ATTRS),0x9000123400)
        self.assertEqual(struct.unpack("<4I",machine.uc.mem_read(machine.DESCS,16)),(0x123400,0x80090,1659,0x423ac))
    def test_missing_residency_clears_gpu_addresses_but_not_format_stride_or_count(self):
        machine=MeshMachine();machine.relocation(resident=False)
        self.assertEqual(machine.readq(machine.MESH+0x58),0)
        self.assertEqual(machine.readq(machine.ATTRS),0x9000123400)
        self.assertEqual(struct.unpack("<4I",machine.uc.mem_read(machine.DESCS,16)),(0,0x80000,1659,0x423ac))
    def test_relocation_does_not_override_geometry_counts(self):
        machine=MeshMachine();machine.u(machine.MESH+0x74,8793);machine.relocation()
        self.assertEqual(struct.unpack("<I",machine.uc.mem_read(machine.MESH+0x74,4))[0],8793)


class PrivateMeshTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import json
        root=Path(__file__).resolve().parents[2]/"assets/aion2/star-of-the-stage-female"
        fit=root/"atsu-fit-chest2"
        cls.image=(fit/"native-descriptor-upload.bin").read_bytes()
        cls.upload=json.loads((fit/"native-descriptor-upload.json").read_bytes())
        cls.capture=json.loads((root/"actor-binding-validation/actor-binding-info.pid330-templates.json").read_bytes())
        cls.payload,cls.report=build(cls.image,cls.upload,cls.capture)
    def test_private_records_rebuild_exactly_through_actual_native_mesh_descriptor_loop(self):
        machine=MeshMachine();base=0xb499f20000
        machine.uc.mem_map(base,0x800000);machine.uc.mem_write(base,self.image)
        relocated=relocate(self.payload,self.report,base)
        machine.uc.mem_write(base+PAYLOAD_OFFSET,relocated)
        for lod in range(6):
            with self.subTest(lod=lod):
                mesh=base+PAYLOAD_OFFSET+lod*RECORD_BYTES
                attrs,descs=machine.readq(mesh+0x60),machine.readq(mesh+0x68)
                self.assertEqual(machine.readq(mesh+0x10),base+SHADER_OFFSET)
                self.assertEqual(attrs,mesh+0xd0);self.assertEqual(descs,mesh+0x180)
                expected=bytes(machine.uc.mem_read(descs,112))
                machine.uc.mem_write(descs,bytes([0xa5])*112)
                machine.call(machine.MESH_DESCRIPTORS,mesh,0)
                self.assertEqual(bytes(machine.uc.mem_read(descs,112)),expected)
                for i in range(7):
                    self.assertEqual(struct.unpack("<I",machine.uc.mem_read(attrs+i*24+20,4))[0],1659)
                self.assertEqual(struct.unpack("<I",machine.uc.mem_read(mesh+0x74,4))[0],8793)
    def test_payload_contains_private_tables_for_each_lod_and_no_source_auxiliary_references(self):
        self.assertEqual(len(self.payload),3072)
        for lod in range(6):
            offset=lod*RECORD_BYTES
            self.assertEqual(struct.unpack_from("<Q",self.payload,offset+0x60)[0],PAYLOAD_OFFSET+offset+0xd0)
            self.assertEqual(struct.unpack_from("<Q",self.payload,offset+0x68)[0],PAYLOAD_OFFSET+offset+0x180)
            self.assertEqual(self.payload[offset+0x90:offset+0xd0],bytes(64))
    def test_corrupted_payload_is_refused_before_relocation(self):
        broken=bytearray(self.payload);broken[0]^=1
        with self.assertRaisesRegex(ValueError,"payload differs"):relocate(bytes(broken),self.report,0xb499f20000)
    def test_misaligned_or_overflowing_mapping_is_refused(self):
        for base in (0,0xb499f20001,(1<<48)-0x20000):
            with self.subTest(base=hex(base)),self.assertRaises(ValueError):relocate(self.payload,self.report,base)
    def test_source_auxiliary_pointer_cannot_be_silently_retained(self):
        import copy
        capture=copy.deepcopy(self.capture)
        header=bytearray.fromhex(capture["matches"][0]["mesh_template"]["header"])
        struct.pack_into("<Q",header,0xa0,0x807bf51990)
        capture["matches"][0]["mesh_template"]["header"]=header.hex()
        with self.assertRaisesRegex(ValueError,"auxiliary"):build(self.image,self.upload,capture)
    def test_disagreeing_cpu_gpu_descriptors_are_refused(self):
        import copy
        capture=copy.deepcopy(self.capture)
        descriptors=bytearray.fromhex(capture["matches"][0]["mesh_template"]["descriptors"])
        descriptors[0]^=1
        capture["matches"][0]["mesh_template"]["descriptors"]=descriptors.hex()
        with self.assertRaisesRegex(ValueError,"CPU/GPU"):build(self.image,self.upload,capture)
    def test_owned_geometry_flags_match_actual_native_resident_metadata_publication(self):
        machine=MeshMachine();image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        machine.uc.mem_map(0x19b3000,0x1000)
        machine.uc.mem_write(0x19b3070,image.read(0x15b3070,0x24))
        after=relocate(self.payload,self.report,0xb499f20000)
        frame=machine.STACK+0xf000
        machine.uc.reg_write(UC_X86_REG_R13,machine.MESH);machine.uc.reg_write(UC_X86_REG_RBP,frame)
        for lod in range(6):
            flags=struct.unpack_from("<Q",self.payload,lod*512+0x18)[0]
            self.assertTrue(flags&(1<<46),"captured inactive donor was nonresident")
            machine.q(machine.MESH+0x18,flags);machine.uc.reg_write(UC_X86_REG_RAX,2931)
            machine.uc.emu_start(0x19b3070,0x19b3094,count=100)
            self.assertEqual(machine.readq(machine.MESH+0x18),struct.unpack_from("<Q",after,lod*512+0x18)[0])
            self.assertFalse(machine.readq(machine.MESH+0x18)&(1<<46))
            # The other native branch intentionally publishes zero triangles
            # plus bit46 when no index buffer is resident.
            machine.q(machine.MESH+0x18,flags);machine.uc.reg_write(UC_X86_REG_RAX,1<<46)
            machine.uc.emu_start(0x19b3070,0x19b3094,count=100)
            self.assertEqual(machine.readq(machine.MESH+0x18)&((1<<46)|0xffffff),1<<46)


class RegistrationMachine(MeshMachine):
    REGISTER=0x400000+0x15b2bf0
    SYNC,CONTEXT,CONTEXT_ROW,CONTEXT_END,POP=tuple(0x400000+x for x in (0x15b0c10,0x16ae5e0,0x16aee60,0x16af050,0x15a6e60))
    ROOT=0x7550f20
    def __init__(self):
        super().__init__();image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        for page in (0x19b2000,0x19b3000,0x19b0000,0x1aae000,0x1aaf000,0x19a6000,0x7550000,0x7551000):
            self.uc.mem_map(page,0x1000)
        self.uc.mem_write(self.REGISTER,image.read(0x15b2bf0,0x6bc))
        for address in (self.SYNC,self.CONTEXT,self.CONTEXT_ROW,self.CONTEXT_END,self.POP):self.uc.mem_write(address,b"\xc3")
        self.uc.reg_write(UC_X86_REG_FS_BASE,self.DATA+0xf000)
        self.q(self.DATA+0xf000,self.DATA+0xf000)
        self.q(self.DATA+0xefe8,self.DATA+0xe000)
        self.q(self.DATA+0xe000,self.DATA+0xe100)
        self.q(self.DATA+0xe110,self.EXIT+0x200);self.uc.mem_write(self.EXIT+0x200,b"\xc3")
        self.bank=self.ROOT+0x750+32
        self.q(self.bank,self.DATA+0xd000);self.u(self.bank+0x18,12);self.u(self.bank+0x1c,11)
        # Mesh IDs use the full16-bit range; unlike material IDs they are not
        # packed14-bit bank indices (captured donor handles exceed0x4000).
        self.uc.mem_write(self.DATA+0xd000,struct.pack("<12H",*range(0x9f40,0x9f4c)))
        self.events=[];self.uc.hook_add(UC_HOOK_CODE,self.intercept_registration)
    def intercept_registration(self,uc,address,size,context):
        if address==self.SYNC:self.events.append("sync")
        elif address==self.CONTEXT:uc.reg_write(UC_X86_REG_RAX,self.DATA+0xc000)
        elif address==self.CONTEXT_ROW:uc.reg_write(UC_X86_REG_RAX,self.DATA+0xc100)
        elif address==self.POP:
            assert uc.reg_read(UC_X86_REG_RDI)==self.bank
            count=struct.unpack("<I",self.uc.mem_read(self.bank+0x18,4))[0];assert count>0
            self.u(self.bank+0x18,count-1);self.u(self.bank+0x1c,min(count-1,11))
            uc.reg_write(UC_X86_REG_RAX,self.DATA+0xd000+(count-1)*2)
            self.events.append("mesh-handle")


class MeshRegistrationTests(unittest.TestCase):
    setUpClass=classmethod(PrivateMeshTests.setUpClass.__func__)
    def test_native_unbound_mesh_registration_assigns_independent_handles_and_preserves_owned_streams(self):
        machine=RegistrationMachine();base=0xb499f20000
        machine.uc.mem_map(base,0x800000)
        packet=bytearray(relocate(self.payload,self.report,base))
        # Procedural/unstreamed native branch: no resource key/table dependency.
        # It must not attempt to relocate private attributes through donor files.
        for lod in range(6):
            struct.pack_into("<Q",packet,lod*512+0x50,0)
            struct.pack_into("<H",packet,lod*512+0x48,0xffff)
            struct.pack_into("<H",packet,lod*512+0x4a,0xffff)
        machine.uc.mem_write(base+PAYLOAD_OFFSET,bytes(packet))
        package=machine.DATA+0xb000;mesh_table=machine.DATA+0xa000
        machine.q(package+0x48,mesh_table);machine.u(package+0x50,6)
        for lod in range(6):machine.q(mesh_table+lod*8,base+PAYLOAD_OFFSET+lod*512)
        machine.q(base+SHADER_OFFSET+0x28,machine.DATA+0x9000)
        machine.uc.mem_write(machine.DATA+0x901c,b"\x01")
        machine.call(machine.REGISTER,machine.ROOT,package)
        self.assertEqual(machine.events,["sync"]+["mesh-handle"]*6)
        handles=[]
        for lod in range(6):
            mesh=base+PAYLOAD_OFFSET+lod*512
            handle=struct.unpack("<H",machine.uc.mem_read(mesh+0x48,2))[0];handles.append(handle)
            self.assertEqual(handle,0x9f4b-lod)
            self.assertEqual(bytes(machine.uc.mem_read(mesh+0x58,0x78)),bytes(packet[lod*512+0x58:lod*512+0xd0]))
            self.assertEqual(bytes(machine.uc.mem_read(mesh+0xd0,168)),bytes(packet[lod*512+0xd0:lod*512+0x178]))
            self.assertEqual(bytes(machine.uc.mem_read(mesh+0x180,112)),bytes(packet[lod*512+0x180:lod*512+0x1f0]))
        self.assertEqual(len(set(handles)),6)


if __name__=="__main__":unittest.main()

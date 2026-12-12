"""Execute the actual assembly filter and native-prologue trampoline offline.

The renderer body is replaced by an ABI-observation stub, not a rendering mock
used as visual proof. The first20 bytes are the actual supported native prologue.
"""
from pathlib import Path
import struct
import unittest

from unicorn import UC_PROT_EXEC,UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RCX,
                              UC_X86_REG_R8,UC_X86_REG_R9,UC_X86_REG_XMM0)
from test_mesh_binding import MeshMachine
from gear_kinds import Image


class Machine(MeshMachine):
    CODE=0x757ff40
    BODY=0x400000+0xc42b24
    def __init__(self):
        super().__init__();self.uc.mem_map(0x757f000,0x1000);self.uc.mem_map(0x1042000,0x1000)
        self.state_address=self.DATA+0x8000;self.entry_start=self.DATA+0x1000
        self.native_calls=[];self.uc.hook_add(UC_HOOK_CODE,self.capture)
        image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        header=image.read(0xc42b10,20)
        self.asserted_prologue=header
        expected=bytes.fromhex("55 48 89 e5 41 57 41 56 41 55 41 54 53 48 81 ec c8 00 00 00")
        assert header==expected
        blob=Path(__file__).with_name("draw_filter_hook.bin").read_bytes()
        self.uc.mem_write(self.CODE,blob.replace(struct.pack("<Q",0x1122334455667788),struct.pack("<Q",self.state_address)))
        trampoline=header+b"\x49\xbb"+struct.pack("<Q",self.BODY)+b"\x41\xff\xe3"
        self.uc.mem_write(self.CODE+0x80,trampoline)
        # Native body substitute unwinds the exact native prologue. A code hook
        # below observes arguments before this stub touches any registers.
        self.uc.mem_write(self.BODY,bytes.fromhex("48 81 c4 c8 00 00 00 5b 41 5c 41 5d 41 5e 41 5f 5d c3"))
        self.q(self.state_address,self.CODE+0x80);self.q(self.state_address+8,self.entry_start)
        # No data read from executable title text is permitted, including the
        # trampoline's absolute jump (movabs+jmp, not a RIP data-pointer load).
        self.uc.mem_protect(0x1042000,0x1000,UC_PROT_EXEC)
        self.uc.mem_protect(0x757f000,0x1000,UC_PROT_EXEC)
    def capture(self,uc,address,size,context):
        if address==self.BODY:
            self.native_calls.append(tuple(uc.reg_read(reg) for reg in (
                UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RCX,UC_X86_REG_R8,UC_X86_REG_R9,UC_X86_REG_XMM0)))
    def run(self,index,extra=0):
        entry=self.entry_start+index*32+extra
        self.uc.reg_write(UC_X86_REG_RCX,entry);self.uc.reg_write(UC_X86_REG_R8,0x1234)
        self.uc.reg_write(UC_X86_REG_R9,0x5678);self.uc.reg_write(UC_X86_REG_XMM0,0x3f800000)
        self.call(self.CODE,0x111,0x222,0x333)
        return (0x111,0x222,0x333,entry,0x1234,0x5678,0x3f800000)


class DrawFilterTests(unittest.TestCase):
    def test_imported_six_lods_forward_all_integer_and_vector_arguments(self):
        machine=Machine()
        for i in range(6):
            expected=machine.run(i);self.assertEqual(machine.native_calls[-1],expected)
        self.assertEqual((machine.readq(machine.state_address+16),machine.readq(machine.state_address+24)),(6,0))
    def test_other_53_native_mesh_entries_never_enter_renderer(self):
        machine=Machine()
        for i in range(6,59):machine.run(i)
        self.assertEqual(machine.native_calls,[])
        self.assertEqual((machine.readq(machine.state_address+16),machine.readq(machine.state_address+24)),(53,53))
    def test_unrelated_actor_entries_and_misaligned_addresses_are_forwarded(self):
        machine=Machine()
        for index,extra in ((-1,0),(59,0),(16552,0),(6,1),(58,31)):
            self.assertEqual(machine.run(index,extra),machine.native_calls[-1])
        self.assertEqual(machine.readq(machine.state_address+24),0)
    def test_filter_never_writes_binding_or_original_draw_memory(self):
        machine=Machine();before=bytes(machine.uc.mem_read(machine.entry_start,59*32))
        for i in range(59):machine.run(i)
        self.assertEqual(bytes(machine.uc.mem_read(machine.entry_start,59*32)),before)


if __name__=="__main__":unittest.main()

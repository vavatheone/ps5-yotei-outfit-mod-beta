"""Run compiled draw-key trace and the actual title key packer, with no renderer mocks."""
import ctypes
from pathlib import Path
import struct
import unittest

from unicorn.x86_const import UC_X86_REG_RCX,UC_X86_REG_R8
from unicorn.x86_const import UC_X86_REG_R14
from test_mesh_binding import MeshMachine
from gear_kinds import Image


Q=ctypes.c_uint64;U=ctypes.c_uint32
class Row(ctypes.LittleEndianStructure):
    _fields_=[(name,Q) for name in ("entry","definition","shader","key")]+[("effect",U),("actor_index",U),("context",Q)]
class State(ctypes.LittleEndianStructure):
    _fields_=[(name,Q) for name in ("magic","original","entries","source_shader")]
    _fields_ += [(name,U) for name in ("binding_count","busy","total","actor_hits","donor_hits","sampled")]
    _fields_ += [("rows",Row*64)]


class Machine(MeshMachine):
    TRACE=0x757f600
    BLOB="draw_trace_hook.bin"
    PACK=0x400000+0xc429f0
    def __init__(self):
        super().__init__();self.uc.mem_map(0x757e000,0x2000);self.uc.mem_map(0x1042000,0x1000)
        image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        self.uc.mem_write(0x1042000,image.read(0xc42000,0x1000))
        self.state_address=self.DATA+0x7000;self.entry=self.DATA+0x6000
        self.mesh,self.shader=self.DATA+0x4000,self.DATA+0x5000
        blob=Path(__file__).with_name(self.BLOB).read_bytes()
        self.uc.mem_write(self.TRACE,blob.replace(struct.pack("<Q",0x1122334455667788),struct.pack("<Q",self.state_address)))
        state=State();state.magic=0x3143525444575959;state.original=self.PACK
        state.entries=self.entry;state.binding_count=2;state.source_shader=self.shader
        self.uc.mem_write(self.state_address,bytes(state))
        for i in range(2):
            self.q(self.entry+i*32,self.mesh);self.q(self.entry+i*32+8,self.shader)
            self.uc.mem_write(self.entry+i*32+0x12,b"\x02")
        self.uc.mem_write(self.mesh+0x48,struct.pack("<H",0xb6e8))
        self.uc.mem_write(self.shader+0x88,struct.pack("<H",0x6213))
    def state(self):return State.from_buffer_copy(bytes(self.uc.mem_read(self.state_address,ctypes.sizeof(State))))
    def run(self,entry=None,function=None):
        self.uc.reg_write(UC_X86_REG_RCX,0x123);self.uc.reg_write(UC_X86_REG_R8,0)
        # MeshMachine.call truncates integer returns to32 bits; inspect RAX for
        # the real64-bit packed key instead.
        self.call(function or self.TRACE,0x22,0,self.entry if entry is None else entry)
        from unicorn.x86_const import UC_X86_REG_RAX
        return self.uc.reg_read(UC_X86_REG_RAX)


class DrawTraceTests(unittest.TestCase):
    def test_trace_preserves_actual_native_packed_key_and_records_actor_identity(self):
        machine=Machine();native=machine.run(function=machine.PACK);traced=machine.run()
        expected=((0xb6e8<<16)+((0x6213&0x3fff)<<33)+(0x123<<47)+(2<<59))&0xffffffffffffffff
        self.assertEqual(native,expected);self.assertEqual(traced,native)
        state=machine.state()
        self.assertEqual((state.busy,state.total,state.actor_hits,state.donor_hits,state.sampled),(0,1,1,1,1))
        row=state.rows[0]
        self.assertEqual((row.entry,row.definition,row.shader,row.key,row.actor_index),
                         (machine.entry,machine.mesh,machine.shader,expected,0))
    def test_donor_shader_is_detected_in_separate_renderer_binding_copy(self):
        machine=Machine();copy=machine.DATA+0x9000
        machine.uc.mem_write(copy,bytes(machine.uc.mem_read(machine.entry,32)))
        machine.run(entry=copy);state=machine.state()
        self.assertEqual((state.actor_hits,state.donor_hits,state.rows[0].actor_index),(0,1,0xffffffff))
    def test_second_actor_entry_has_correct_index(self):
        machine=Machine();machine.run(machine.entry+32)
        self.assertEqual(machine.state().rows[0].actor_index,1)
    def test_bounded_sample_does_not_overrun_owned_state(self):
        machine=Machine();sentinel=machine.state_address+ctypes.sizeof(State)
        machine.uc.mem_write(sentinel,b"owned-state-end")
        for i in range(80):machine.run()
        state=machine.state();self.assertEqual((state.total,state.sampled,state.busy),(80,80,0))
        self.assertEqual(machine.uc.mem_read(sentinel,15),b"owned-state-end")
    def test_bad_trace_magic_forwards_without_recording(self):
        machine=Machine();machine.q(machine.state_address,0)
        self.assertEqual(machine.run(),machine.run(function=machine.PACK))
        self.assertEqual((machine.state().total,machine.state().busy),(0,0))
    def test_idle_rpc_slot_fits_trace_and_does_not_touch_actor_controller(self):
        class RpcSlotMachine(Machine):TRACE=0x757ef20
        machine=RpcSlotMachine()
        self.assertLessEqual(len(Path(__file__).with_name("draw_trace_hook.bin").read_bytes()),224)
        machine.uc.mem_write(0x757f600,b"actor-controller-preserved")
        self.assertEqual(machine.run(),machine.run(function=machine.PACK))
        self.assertEqual(machine.uc.mem_read(0x757f600,26),b"actor-controller-preserved")
    def test_context_variant_captures_native_r14_before_compiler_prologue(self):
        class ContextMachine(Machine):BLOB="draw_context_hook.bin"
        machine=ContextMachine();context=0x101bc1a1e0
        machine.uc.reg_write(UC_X86_REG_R14,context)
        self.assertEqual(machine.run(),machine.run(function=machine.PACK))
        self.assertEqual(machine.state().rows[0].context,context)
        self.assertEqual(machine.uc.reg_read(UC_X86_REG_R14),context)


if __name__=="__main__":unittest.main()

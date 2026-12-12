"""Compiled actor controller plus actual title replacement/manager-update code.

Native direct/deferred renderer publication is executed too. Outer kernel and
resource dependencies remain mocked; this does not validate live frame timing.
"""
import ctypes
from pathlib import Path
import struct
import unittest

from unicorn import UcError
from unicorn.x86_const import UC_X86_REG_RAX,UC_X86_REG_RDI,UC_X86_REG_RSI,UC_X86_REG_RDX,UC_X86_REG_RIP,UC_X86_REG_RSP
from test_material_registration import MaterialMachine
from gear_kinds import Image

Q=ctypes.c_uint64;U=ctypes.c_uint32
class State(ctypes.LittleEndianStructure):
    _fields_=[(name,Q) for name in ("magic","get_tid","expected_tid","replace_fn","hero","mesh_set","manager","entries","definition","source_shader","private_shader","fx","saved","auxiliary","auxiliary_saved")]
    _fields_ += [(name,U) for name in ("request","status","bound","matches","binding_count","nodes","seen_private","restored")]
    _fields_ += [("cached_private",U)]
    _fields_ += [("direct_cache",U)]
    _fields_ += [("stage",U)]

class ActorMachine(MaterialMachine):
    ACTOR_CODE,ACTOR_STATE=0x757f600,0x757fe80
    REPLACE,UPDATE,MARK,NOOP=tuple(0x400000+x for x in (0x142c4d0,0xdd5080,0x15b45a0,0x13d9a20))
    MANAGER,DEFINITION,ENTRIES=0x1000504000,0x1000505000,0x1000508000
    REF,REF_DATA,AUX=0x100050e000,0x100050d000,0x1000510000
    RENDERER,RENDER_ROWS=0x7550f20,0x1000518000
    DEFERRED=0x400000+0x15b3950
    def __init__(self):
        super().__init__();self.run(6)
        image=Image(Path(__file__).resolve().parents[3]/"yotei-eboot.bin")
        self.uc.mem_map(0x1000500000,0x20000)
        for address,size in ((0x182c000,0x1000),(0x11d5000,0x1000),(0x19b3000,0x2000),(0x17d9000,0x1000)):
            self.uc.mem_map(address,size)
        self.uc.mem_write(self.REPLACE,image.read(0x142c4d0,0x39b))
        self.uc.mem_write(self.UPDATE,image.read(0xdd5080,0x18f))
        self.uc.mem_write(self.MARK,image.read(0x15b45a0,0x15b46fb-0x15b45a0))
        self.uc.mem_write(self.DEFERRED,image.read(0x15b3950,0x15b3afe-0x15b3950))
        self.uc.mem_write(self.NOOP,b"\xc3")
        blob=Path(__file__).with_name("actor_binding_hook.bin").read_bytes()
        self.uc.mem_write(self.ACTOR_CODE,blob.replace(struct.pack("<Q",0x1122334455667788),struct.pack("<Q",self.ACTOR_STATE)))
        self.q(self.HERO+0x2d8,self.MANAGER);self.q(self.HERO+0x30,0x1000509000)
        self.q(0x1000509000+0x318,0x100050a000)
        self.q(self.MESHSET+0x28,self.AUX);self.u(self.MESHSET+0x10,1795)
        self.q(self.MANAGER+0x48,self.DEFINITION);self.q(self.MANAGER+0x70,self.ENTRIES)
        self.q(self.MANAGER+0xc8,0x100050c000)
        self.q(self.MANAGER+0x68,self.HERO);self.u(self.MANAGER+0x3c,1)
        self.q(self.HERO,0x100051a000);self.q(0x100051a028,0x100051a100)
        self.uc.mem_write(0x100051a100,b"\xb8\x09\x00\x00\x00\xc3")
        self.q(self.RENDERER+0x148,self.RENDER_ROWS)
        self.u(self.DEFINITION+8,2);self.q(self.MANAGER+0x30,self.REF)
        self.q(self.REF+0x18,self.REF_DATA);self.u(self.REF+0x20,1)
        self.u(self.FX+0x88,1);self.q(self.FX+0x90,0x100050f000)
        self.q(0x100050f000,0x100050f100);self.q(0x100050f100,0x100050f200);self.q(0x100050f220,self.NOOP)
        state=State();state.magic=0x31444e42414f5959;state.get_tid=self.TID;state.expected_tid=self.tid
        state.replace_fn=self.REPLACE;state.hero=self.HERO;state.mesh_set=self.MESHSET;state.manager=self.MANAGER
        state.definition=self.DEFINITION;state.entries=self.ENTRIES;state.source_shader=self.SOURCE_SHADER
        state.private_shader=self.shader;state.fx=self.FX;state.saved=self.shader+0x1000
        state.auxiliary=self.AUX;state.auxiliary_saved=self.shader+0x2000;state.matches=state.binding_count=2;state.nodes=1795
        state.direct_cache=1
        for i,definition in enumerate((self.SOURCE_MESH,0x1000506000)):
            self.q(definition+0x10,self.SOURCE_SHADER)
            row=struct.pack("<4Q",definition,self.SOURCE_SHADER,0,0xffff)
            self.uc.mem_write(self.ENTRIES+i*32,row)
            self.uc.mem_write(state.saved+i*40,struct.pack("<II",i,0)+row)
            self.uc.mem_write(self.REF_DATA+0x30+i*2,b"\x06\x40")
        aux=bytes([0x3c])*10770;self.uc.mem_write(self.AUX,aux);self.uc.mem_write(state.auxiliary_saved,aux)
        self.uc.mem_write(self.ACTOR_STATE,bytes(state));self.events=[];self.replace_calls=0;self.skip_restore=False
    def actor_state(self):return State.from_buffer_copy(bytes(self.uc.mem_read(self.ACTOR_STATE,ctypes.sizeof(State))))
    def intercept(self,uc,address,*args):
        if address==self.REPLACE:
            self.replace_calls+=1;self.events.append("actor-replace")
            assert uc.reg_read(UC_X86_REG_RDI)==self.HERO and uc.reg_read(UC_X86_REG_RSI)==self.SOURCE_SHADER
            if self.skip_restore and uc.reg_read(UC_X86_REG_RDX)==self.SOURCE_SHADER:
                stack=uc.reg_read(UC_X86_REG_RSP);uc.reg_write(UC_X86_REG_RIP,self.readq(stack));uc.reg_write(UC_X86_REG_RSP,stack+8)
            return
        if address==self.MARK:
            index=uc.reg_read(UC_X86_REG_RDX);assert uc.reg_read(UC_X86_REG_RSI)==self.MANAGER
            self.events.append(("renderer-mark",index))
            return
        if address==self.DEFERRED:
            self.events.append("renderer-deferred")
            return
        super().intercept(uc,address,*args)
    def run_actor(self,command=1):
        self.u(self.ACTOR_STATE+State.request.offset,command)
        stack=self.STACK+0xf008;self.q(stack,self.EXIT);self.uc.reg_write(UC_X86_REG_RSP,stack)
        self.uc.emu_start(self.ACTOR_CODE,0,count=2000000)
        assert self.uc.reg_read(UC_X86_REG_RIP)==self.EXIT
        return self.actor_state()

class ActorTests(unittest.TestCase):
    def test_deferred_cache_does_not_index_compact_render_table_by_mesh_index(self):
        machine=ActorMachine();machine.uc.mem_write(0x100050c00e,b"\x02")
        state=machine.actor_state();state.direct_cache=0;machine.uc.mem_write(machine.ACTOR_STATE,bytes(state))
        machine.q(machine.MANAGER+0x30,0)
        machine.uc.mem_write(machine.HERO+0x508,struct.pack("<f",1.25))
        state=machine.run_actor(1)
        self.assertEqual((state.status,state.seen_private,state.cached_private,state.bound),(2,2,0,1))
        self.assertEqual(machine.events.count("renderer-deferred"),2)
        self.assertEqual(bytes(machine.uc.mem_read(machine.RENDER_ROWS+80,16)),struct.pack("<QBBBBf",0,1,0,1,0,1.25))
        state=machine.run_actor(2)
        self.assertEqual((state.status,state.restored,state.bound),(3,1,0))
        self.assertEqual(machine.events.count("renderer-deferred"),4)
    def test_deferred_negative_slot_skips_owner_and_renderer_table_access(self):
        machine=ActorMachine();machine.uc.mem_write(0x100050c00e,b"\x02")
        state=machine.actor_state();state.direct_cache=0;machine.uc.mem_write(machine.ACTOR_STATE,bytes(state))
        machine.u(machine.MANAGER+0x3c,0xffffffff)
        machine.q(machine.MANAGER+0x68,0);machine.q(machine.RENDERER+0x148,0)
        state=machine.run_actor(1)
        self.assertEqual((state.status,state.seen_private,state.bound),(2,2,1))
        self.assertEqual(machine.events.count("renderer-deferred"),2)
        self.assertEqual(machine.run_actor(2).restored,1)
    def test_deferred_publication_with_captured_pid330_flags_and_owner_type(self):
        # Read-only PID330 observation: type 0x0d, slot 264, scalar 0.25.
        # Pointer addresses remain synthetic; this is not a replay of the crash.
        machine=ActorMachine();machine.u(0x100050c00c,159588352)
        machine.uc.mem_write(machine.MANAGER+0x38,b"\x4b");machine.u(machine.MANAGER+0x3c,264)
        machine.uc.mem_write(0x100051a100,b"\xb8\x0d\x00\x00\x00\xc3")
        machine.uc.mem_write(machine.HERO+0x508,struct.pack("<f",0.25))
        # A positive definition+0x48 reproduces bit 2 in the observed row+9.
        # The definition count itself was not included in the live capture.
        machine.u(machine.DEFINITION+0x48,1)
        state=machine.actor_state();state.direct_cache=0;machine.uc.mem_write(machine.ACTOR_STATE,bytes(state))
        state=machine.run_actor(1)
        self.assertEqual((state.status,state.seen_private,state.bound),(2,2,1))
        self.assertEqual(bytes(machine.uc.mem_read(machine.RENDER_ROWS+264*80,16)),struct.pack("<QBBBBf",machine.REF,1,6,4,0,0.25))
        self.assertEqual(machine.run_actor(2).restored,1)
    def test_deferred_invalid_owner_faults_after_first_binding_write(self):
        machine=ActorMachine();machine.uc.mem_write(0x100050c00e,b"\x02")
        state=machine.actor_state();state.direct_cache=0;machine.uc.mem_write(machine.ACTOR_STATE,bytes(state))
        machine.q(machine.MANAGER+0x68,0)
        with self.assertRaises(UcError):machine.run_actor(1)
        self.assertEqual(machine.uc.reg_read(UC_X86_REG_RIP),machine.DEFERRED+0xa8)
        self.assertEqual(machine.readq(machine.ENTRIES+8),machine.shader)
        self.assertEqual(machine.readq(machine.ENTRIES+40),machine.SOURCE_SHADER)
        self.assertEqual((machine.actor_state().request,machine.actor_state().bound),(1,1))
    def test_deferred_missing_renderer_table_faults_at_publication_write(self):
        machine=ActorMachine();machine.uc.mem_write(0x100050c00e,b"\x02")
        state=machine.actor_state();state.direct_cache=0;machine.uc.mem_write(machine.ACTOR_STATE,bytes(state))
        machine.q(machine.RENDERER+0x148,0)
        with self.assertRaises(UcError):machine.run_actor(1)
        self.assertEqual(machine.uc.reg_read(UC_X86_REG_RIP),machine.DEFERRED+0x128)
        self.assertEqual(machine.readq(machine.ENTRIES+8),machine.shader)
    def test_actual_native_actor_replacement_switches_and_restores_all_records(self):
        machine=ActorMachine();state=machine.run_actor(1)
        self.assertEqual((state.status,state.seen_private,state.bound),(2,2,1))
        self.assertEqual(state.cached_private,2)
        self.assertEqual(machine.replace_calls,1)
        self.assertEqual(state.stage,6)
        state=machine.run_actor(2)
        self.assertEqual((state.status,state.restored,state.bound),(3,1,0))
        self.assertEqual(machine.replace_calls,2)
        self.assertEqual(state.stage,8)
        self.assertEqual(machine.readq(machine.ENTRIES+8),machine.SOURCE_SHADER)
        self.assertEqual(machine.readq(machine.ENTRIES+40),machine.SOURCE_SHADER)
        self.assertEqual(machine.run(5).material.registered,0)
        self.assertEqual(machine.run(2).owned_pages,0)
    def test_changed_hero_prevents_any_actor_replacement(self):
        machine=ActorMachine();machine.q(0x57c4308,0);state=machine.run_actor(1)
        self.assertEqual((state.status,state.bound,machine.replace_calls),(4,0,0))
    def test_nontrivial_effect_callback_is_refused_before_binding(self):
        machine=ActorMachine();machine.q(0x100050f220,machine.NOOP+16)
        machine.uc.mem_write(machine.NOOP+16,b"\xc3");state=machine.run_actor(1)
        self.assertEqual((state.status,state.bound,machine.replace_calls),(6,0,0))
    def test_existing_third_party_override_is_not_overwritten(self):
        machine=ActorMachine();machine.q(machine.ENTRIES+8,0x100050c000);state=machine.run_actor(1)
        self.assertEqual((state.status,state.bound,machine.replace_calls),(4,0,0))
    def test_changed_auxiliary_metadata_is_refused_before_binding(self):
        machine=ActorMachine();machine.uc.mem_write(machine.AUX,b"\x01");state=machine.run_actor(1)
        self.assertEqual((state.status,state.bound,machine.replace_calls),(7,0,0))
    def test_matching_particle_component_is_refused_before_binding(self):
        machine=ActorMachine();component=0x1000514000;vtable=0x1000515000;getter=0x1000516000;data=0x1000517000
        machine.q(machine.HERO+0x288,component);machine.q(component,vtable);machine.q(vtable+0x28,getter)
        machine.uc.mem_write(getter,b"\xb8\x26\x01\x00\x00\xc3");machine.q(component+0x30,data)
        state=machine.run_actor(1);self.assertEqual((state.status,state.bound,machine.replace_calls),(5,0,0))
    def test_failed_restore_protects_material_and_mapping_until_recovery(self):
        machine=ActorMachine();machine.skip_restore=True;state=machine.run_actor(1)
        self.assertEqual((state.status,state.bound,state.restored),(2,1,0))
        self.assertEqual(machine.run(5).material.registered,1)
        self.assertEqual(machine.run(2).owned_pages,64)
        state=machine.run_actor(2)
        self.assertEqual((state.bound,state.restored),(1,0))
        self.assertEqual(machine.run(2).owned_pages,64)
        machine.skip_restore=False;state=machine.run_actor(2)
        self.assertEqual((state.status,state.bound,state.restored),(3,0,1))
        self.assertEqual(machine.run(5).material.registered,0)
        self.assertEqual(machine.run(2).owned_pages,0)
    def test_restore_without_apply_is_refused(self):
        machine=ActorMachine();state=machine.run_actor(2)
        self.assertEqual((state.status,state.bound,machine.replace_calls),(8,0,0))

if __name__=="__main__":unittest.main()

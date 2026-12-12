"""Run the assembly trace around the native binder/setter fixture.

The fixture's four unsupported AVX moves use byte-guarded copy semantics; real
ordinal and hardware-map selection and the assembly wrapper execute in Unicorn.
"""
import ctypes
from pathlib import Path
import struct
import unittest

from test_draw_trace import State
from test_material_draw_binding import NativeSetterMachine


class TextureSetTraceMachine(NativeSetterMachine):
    CODE=0x757ef20
    TRACE_STATE=NativeSetterMachine.DATA+0x8000
    def __init__(self):
        super().__init__();self.uc.mem_map(0x757e000,0x1000)
        blob=Path(__file__).with_name("texture_set_trace_hook.bin").read_bytes()
        marker=struct.pack("<Q",0x1122334455667788);assert blob.count(marker)==1 and len(blob)<=224
        self.uc.mem_write(self.CODE,blob.replace(marker,struct.pack("<Q",self.TRACE_STATE)))
        state=State();state.magic=0x3143525444575959;state.original=self.SET
        state.source_shader=struct.unpack_from("<Q",self.descriptors[0])[0]
        self.uc.mem_write(self.TRACE_STATE,bytes(state))
        site=self.BIND+(0x13da98d-0x13da860)
        assert bytes(self.uc.mem_read(site,5))==bytes.fromhex("e87ec63400")
        self.uc.mem_write(site,b"\xe8"+struct.pack("<i",self.CODE-site-5))
    def trace(self):return State.from_buffer_copy(bytes(self.uc.mem_read(self.TRACE_STATE,ctypes.sizeof(State))))


class TextureSetTraceTests(unittest.TestCase):
    def test_native_copy_and_trace_observe_same_private_base_address(self):
        machine=TextureSetTraceMachine();machine.bind([(0x200,0)])
        state=machine.trace();row=state.rows[0]
        key=struct.unpack_from("<Q",machine.descriptors[0])[0]
        self.assertEqual((state.busy,state.total,state.donor_hits,state.sampled),(0,1,1,1))
        self.assertEqual((row.entry,row.definition,row.shader,row.key,row.effect,row.actor_index,row.context),
            (machine.STATE+0x38+0x70,machine.DATA+0x11000,key,key,0,0,machine.DATA+0x11200))
        self.assertEqual(machine.output(1,0),machine.descriptors[0])
    def test_unmatched_descriptor_still_forwards_but_is_not_sampled(self):
        machine=TextureSetTraceMachine();machine.bind([(0x200,1)])
        self.assertEqual(machine.output(1,0),machine.descriptors[1])
        state=machine.trace();self.assertEqual((state.total,state.donor_hits,state.sampled,state.busy),(1,0,0,0))
    def test_unused_hardware_slot_records_skip_without_dereferencing_output(self):
        machine=TextureSetTraceMachine();machine.uc.mem_write(machine.DATA+0x11100,struct.pack("<H",0x7fff))
        machine.bind([(0x200,0)]);row=machine.trace().rows[0]
        self.assertEqual((row.actor_index,row.context,row.key),(0x7fff,0,0))
        self.assertEqual(machine.output(1,0),bytes(32))
    def test_register_beyond_program_count_records_skip(self):
        machine=TextureSetTraceMachine();machine.uc.mem_write(machine.DATA+0x1102e,b"\0\0")
        machine.bind([(0x200,0)]);row=machine.trace().rows[0]
        self.assertEqual((row.actor_index,row.context,row.key),(0xffffffff,0,0))
    def test_spilled_userdata_address_matches_native_destination(self):
        machine=TextureSetTraceMachine();machine.bind([(0x207,0)])
        row=machine.trace().rows[0]
        self.assertEqual((row.actor_index,row.context),(56,machine.DATA+0x11860))
        self.assertEqual(row.key,row.shader)
    def test_bounded_rows_do_not_overrun_trace_state(self):
        machine=TextureSetTraceMachine();sentinel=machine.TRACE_STATE+ctypes.sizeof(State)
        machine.uc.mem_write(sentinel,b"end-of-trace")
        for _ in range(80):machine.bind([(0x200,0)])
        state=machine.trace();self.assertEqual((state.total,state.sampled,state.busy),(80,80,0))
        self.assertEqual(machine.uc.mem_read(sentinel,12),b"end-of-trace")


if __name__=="__main__":unittest.main()

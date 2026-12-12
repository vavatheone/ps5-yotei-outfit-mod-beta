"""Execute the actual x86-64 control blob under Unicorn with mocked engine calls.

These tests verify call ordering, ownership, and cancellation, not PS5 rendering.
Run with the temporary Unicorn package on PYTHONPATH after build-control.sh.
"""
import ctypes
from pathlib import Path
import struct
import unittest

from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_RAX, UC_X86_REG_RBP, UC_X86_REG_RCX,
                              UC_X86_REG_RDI, UC_X86_REG_RDX, UC_X86_REG_RIP,
                              UC_X86_REG_RSI, UC_X86_REG_RSP, UC_X86_REG_R8, UC_X86_REG_R9)


Q = ctypes.c_uint64
U = ctypes.c_uint32
I = ctypes.c_int32


class ModelTarget(ctypes.LittleEndianStructure):
    _fields_ = [("index", U), ("normal", U), ("spa", U), ("reserved", U), ("key", Q)]


class State(ctypes.LittleEndianStructure):
    _fields_ = [(name, Q) for name in ("magic", "base", "original_pad", "get_tid", "calls", "caller", "tid")]
    _fields_ += [("frames", Q * 6)]
    _fields_ += [(name, Q) for name in ("modifier", "hero", "toggles", "failures", "allowed_tid")]
    _fields_ += [(name, U) for name in ("mode", "active", "busy", "buttons")]
    _fields_ += [("handle", I), ("last_rc", I)]
    _fields_ += [(name, U) for name in ("chord_held", "connected", "command", "status")]
    _fields_ += [(name, Q) for name in ("body", "body_manager", "body_hero")]
    _fields_ += [(name, U) for name in ("body_owned", "body_pending", "body_ticks", "revision", "code_size", "reserved")]
    _fields_ += [("code_hash", Q)]
    _fields_ += [("original_profile", Q), ("spa_profile", Q), ("profile_stable", U), ("profile_padding", U)]
    _fields_ += [(name, Q) for name in ("model_hero", "model_mesh", "model_info", "model_source", "model_table", "model_alias", "model_local", "model_effective")]
    _fields_ += [(name, U) for name in ("model_bits", "model_count", "model_active", "model_status")]
    _fields_ += [("model_target", ModelTarget * 32)]
    _fields_ += [("model_preset_loaded", U), ("model_preset_nodes", U), ("model_preset_flags", ctypes.c_uint8 * 160)]
    _fields_ += [("model_native_wait", U), ("model_reserved", U)]
    _fields_ += [(name, U) for name in ("torso_enabled", "torso_held", "torso_request", "torso_ack", "torso_status", "torso_active")]
    _fields_ += [(name, Q) for name in ("garment_alloc_fn", "garment_map_fn", "garment_unmap_fn", "garment_release_fn", "garment_dms_fn",
                                     "garment_memory_address", "garment_memory_physical", "garment_memory_bytes")]
    _fields_ += [("garment_memory_command",U),("garment_memory_status",U),("garment_memory_rc",I),("garment_memory_reserved",U)]
    _fields_ += [("garment_available_fn",Q),("garment_available_address",Q),("garment_available_bytes",Q),
                 ("garment_available_rc",I),("garment_available_reserved",U)]


class Machine:
    BASE = 0x400000
    CODE, STATE = 0x757e000, 0x757f000
    HERO, MANAGER = 0x1023592640, 0x1019372aa0
    BODY, MOD, DEFINITION = 0x1020bc11c0, 0x1022520a40, 0x80305b7b90
    PROFILE = 0x80305b80b8
    SPA_PROFILE = PROFILE + 40 * 0x138
    PAD_FN, EXIT, STACK, PAD = 0x8000001000, 0x8000003000, 0x7000000000, 0x7000008000

    def __init__(self):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_64)
        self.mapped = set()
        for start, size in ((self.CODE, 0x2000), (self.STACK, 0x10000), (0x8000000000, 0x4000),
                            (0x1023590000, 0x10000), (0x1019370000, 0x10000),
                            (0x1020bc0000, 0x10000), (0x1022520000, 0x10000),
                            (0x80305b7000, 0x8000), (0x57c4000, 0x1000), (0x5492000, 0x1000)):
            self.map(start, size)
        self.native = {
            self.PAD_FN: self.pad,
            self.BASE + 0xd3b1f0: self.ensure,
            self.BASE + 0x16aed50: self.allocate,
            self.BASE + 0xdc9fb0: self.construct,
            self.BASE + 0xdca3b0: self.enable,
            self.BASE + 0xdca630: self.set_armor_mask,
            self.BASE + 0xce9740: self.set_profile,
            self.BASE + 0xcdf3f0: self.set_body_state,
            self.BASE + 0xefa300: self.destroy,
        }
        for address in self.native:
            self.map(address & ~0xfff, 0x1000)
            self.uc.mem_write(address, b"\xc3")
        blob = Path(__file__).with_name("control_hook.bin").read_bytes()
        blob = blob.replace(struct.pack("<Q", 0x1122334455667788), struct.pack("<Q", self.STATE))
        self.uc.mem_write(self.CODE, blob)
        self.q(self.BASE + 0x53c4308, self.HERO)
        self.object(self.HERO, 0x1cdc658)
        self.q(self.HERO + 0x788, self.MANAGER)
        self.object(self.MANAGER, 0x1cda5a8)
        self.q(self.MANAGER + 0x60, 0x1019378000)
        self.u(self.DEFINITION + 0x360, 0x12)
        self.q(self.DEFINITION + 0x3e0, self.PROFILE)
        self.u(self.DEFINITION + 0x3e8, 45)
        self.q(self.SPA_PROFILE, 0xb5db1cbd4dbf0744)
        state = State()
        state.magic = 0x314c544354554f59
        state.base = self.BASE
        state.original_pad = self.PAD_FN
        state.tid = state.allowed_tid = 101747
        state.mode, state.revision, state.handle = 2, 2, -1
        self.uc.mem_write(self.STATE, bytes(state))
        self.buttons = 0
        self.accept_profile = True
        self.fail_ensure = False
        self.events = []
        self.uc.hook_add(UC_HOOK_CODE, self.intercept)

    def map(self, address, size):
        for at in range(address, address + size, 0x1000):
            if at not in self.mapped:
                self.uc.mem_map(at, 0x1000)
                self.mapped.add(at)

    def q(self, address, value):
        self.uc.mem_write(address, struct.pack("<Q", value & 0xffffffffffffffff))

    def u(self, address, value):
        self.uc.mem_write(address, struct.pack("<I", value & 0xffffffff))

    def readq(self, address):
        return struct.unpack("<Q", self.uc.mem_read(address, 8))[0]

    def readu(self, address):
        return struct.unpack("<I", self.uc.mem_read(address, 4))[0]

    def object(self, address, vtable):
        self.q(address, self.BASE + vtable)
        self.u(address + 8, 1)
        self.u(address + 12, 0xbedfad96)

    def state(self):
        return State.from_buffer_copy(bytes(self.uc.mem_read(self.STATE, ctypes.sizeof(State))))

    def intercept(self, uc, address, size, _):
        if address in self.native:
            regs = [uc.reg_read(r) for r in (UC_X86_REG_RDI, UC_X86_REG_RSI, UC_X86_REG_RDX,
                                           UC_X86_REG_RCX, UC_X86_REG_R8, UC_X86_REG_R9)]
            value = self.native[address](*regs)
            rsp = uc.reg_read(UC_X86_REG_RSP)
            uc.reg_write(UC_X86_REG_RAX, value or 0)
            uc.reg_write(UC_X86_REG_RIP, self.readq(rsp))
            uc.reg_write(UC_X86_REG_RSP, rsp + 8)

    def pad(self, handle, data, *_):
        self.u(data, self.buttons)
        self.uc.mem_write(data + 76, b"\x01")
        return 0

    def make_body(self):
        self.object(self.BODY, 0x1cd9ec0)
        self.q(self.BODY + 0x30, self.DEFINITION)
        self.q(self.BODY + 0x608, 0xffffffffffffffff)
        self.u(self.BODY + 0x610, 2)
        self.q(self.BODY + 0x628, self.MANAGER)
        self.q(self.BODY + 0x680, self.PROFILE)
        self.q(0x1019378000, self.BODY)
        self.u(self.MANAGER + 0x68, 1)
        self.q(self.MANAGER + 0x230, self.BODY)
        self.q(self.MANAGER + 0x240, self.BODY)

    def ensure(self, manager, kind, style, context, *_):
        assert (manager, kind, style, context) == (self.MANAGER, 0x12, 0xffffffffffffffff, 0)
        self.events.append("ensure_body")
        if self.fail_ensure:
            return 0
        self.make_body()
        return self.BODY

    def allocate(self, size, *_):
        assert size == 0x68
        return self.MOD

    def construct(self, storage, hero, mask, array, selector, enabled):
        assert (storage, hero, mask, selector, enabled) == (self.MOD, self.HERO, 0x3ff, 0xb8e14e33aa481ee4, 1)
        assert self.readq(array) == 0 and self.readu(array + 8) == 0
        self.object(self.MOD, 0x1cdac88)
        self.u(self.MOD + 8, 0)
        self.q(self.MOD + 0x38, hero)
        self.uc.mem_write(self.MOD + 0x40, b"\x00")
        self.enable(storage, enabled, 0, 0, 0, 0)

    def set_armor_mask(self, modifier, mask, *_):
        assert (modifier, mask) == (self.MOD, 0x3ff)
        self.u(modifier + 0x60, mask)

    def set_profile(self, body, profile, info, context, *_):
        assert body == self.BODY and profile in (self.PROFILE, self.SPA_PROFILE) and context == 0
        assert self.readu(info) == 0 and self.readu(info + 8) == 0x61 and self.readq(info + 16) == 0
        self.events.append("spa_profile" if profile == self.SPA_PROFILE else "restore_profile")
        if self.accept_profile or profile == self.PROFILE:
            self.q(body + 0x680, profile)

    def enable(self, modifier, enabled, *_):
        assert modifier == self.MOD
        old = self.uc.mem_read(modifier + 0x40, 1)[0]
        self.uc.mem_write(modifier + 0x40, bytes([enabled]))
        self.u(self.BASE + 0x50927c0, self.readu(self.BASE + 0x50927c0) + enabled - old)
        self.events.append("hide_gear" if enabled else "restore_gear")

    def set_body_state(self, body, state, manager, *_):
        assert (body, state & 0xffffffff, manager) == (self.BODY, 0xffffffff, 0)
        self.events.append("detach_body")

    def destroy(self, body, *_):
        assert body == self.BODY
        self.events.append("destroy_owned_body")
        self.u(self.MANAGER + 0x68, 0)
        self.q(self.MANAGER + 0x230, 0)
        self.q(self.MANAGER + 0x240, 0)
        self.u(body + 12, 0xdeadb0d1)

    def sample(self, buttons=0):
        self.buttons = buttons
        rsp = self.STACK + 0xf000 - 8
        self.q(rsp, self.EXIT)
        for reg, value in ((UC_X86_REG_RSP, rsp), (UC_X86_REG_RBP, 0),
                           (UC_X86_REG_RDI, 1), (UC_X86_REG_RSI, self.PAD)):
            self.uc.reg_write(reg, value)
        self.uc.emu_start(self.CODE, self.EXIT, count=100000)
        assert self.uc.reg_read(UC_X86_REG_RIP) == self.EXIT
        return self.state()

    def finish_activation(self):
        for _ in range(3):
            self.sample()
        return self.state()


@unittest.skipUnless(struct.pack("<Q", 0xb8e14e33aa481ee4) in Path(__file__).with_name("control_hook.bin").read_bytes(),
                     "legacy failed-candidate blob is not part of the current native-group build")
class BodyHookTests(unittest.TestCase):
    def test_body_is_created_and_bound_before_gear_is_hidden(self):
        m = Machine()
        self.assertEqual(m.sample(0x44).active, 0)
        self.assertEqual(m.events, ["ensure_body", "spa_profile"])
        self.assertEqual(m.sample().active, 0)
        self.assertEqual(m.sample().active, 0)
        self.assertEqual(m.sample().active, 1)
        self.assertEqual(m.events, ["ensure_body", "spa_profile", "hide_gear"])

    def test_missing_body_does_not_hide_gear(self):
        m = Machine()
        m.fail_ensure = True
        s = m.sample(0x44)
        self.assertEqual((s.active, s.body_owned, s.failures), (0, 0, 1))
        self.assertNotIn("hide_gear", m.events)

    def test_cached_body_is_reused_and_its_original_profile_restored(self):
        m = Machine()
        m.make_body()
        m.sample(0x44)
        s = m.finish_activation()
        self.assertEqual((s.active, s.body_owned), (1, 0))
        self.assertNotIn("ensure_body", m.events)
        s = m.sample(0x44)
        self.assertEqual(s.active, 0)
        self.assertEqual(m.readq(m.BODY + 0x680), m.PROFILE)
        self.assertNotIn("destroy_owned_body", m.events)

    def test_hold_does_not_repeat_and_second_press_restores(self):
        m = Machine()
        for _ in range(5):
            m.sample(0x44)
        self.assertEqual(m.state().toggles, 1)
        m.sample()
        s = m.sample(0x44)
        self.assertEqual((s.active, s.body_owned, s.toggles), (0, 0, 2))
        self.assertEqual(m.events[-4:], ["restore_gear", "restore_profile", "detach_body", "destroy_owned_body"])

    def test_rejected_profile_times_out_without_hiding(self):
        m = Machine()
        m.accept_profile = False
        m.sample(0x44)
        for _ in range(120):
            m.sample()
        self.assertEqual((m.state().active, m.state().status), (0, 9))
        self.assertNotIn("hide_gear", m.events)
        self.assertIn("destroy_owned_body", m.events)

    def test_native_event_can_adopt_body_without_our_code_destroying_it(self):
        m = Machine()
        m.sample(0x44)
        m.finish_activation()
        m.u(m.BASE + 0x50927c0, 2)
        s = m.sample()
        self.assertEqual((s.active, s.body_owned), (0, 0))
        self.assertNotIn("destroy_owned_body", m.events)

    def test_off_command_cancels_pending_creation(self):
        m = Machine()
        m.accept_profile = False
        m.sample(0x44)
        m.u(m.STATE + State.command.offset, 1)
        s = m.sample()
        self.assertEqual((s.mode, s.active, s.body_pending, s.body_owned, s.command), (0, 0, 0, 0, 0))
        self.assertIn("destroy_owned_body", m.events)

    def test_native_spa_event_blocks_activation(self):
        m = Machine()
        m.make_body()
        m.u(m.BASE + 0x50927c0, 1)
        s = m.sample(0x44)
        self.assertEqual((s.active, s.body_pending, s.status), (0, 0, 5))
        self.assertEqual(m.events, [])


if __name__ == "__main__":
    unittest.main()

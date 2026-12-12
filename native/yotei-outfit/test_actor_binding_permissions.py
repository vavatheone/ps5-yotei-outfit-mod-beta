"""Offline diagnostics for the archived actor-binding attempt's missing VM model."""
from pathlib import Path
import struct
import tarfile
import unittest

from unicorn import UcError, UC_HOOK_MEM_READ_PROT, UC_PROT_EXEC
from unicorn.x86_const import UC_X86_REG_RIP

from gear_kinds import Image
from test_actor_binding import ActorMachine, State


class ActorPermissionTests(unittest.TestCase):
    def setUp(self):
        self.machine = ActorMachine()
        # Keep the original fault reproductions against the archived controller.
        archive = Path(__file__).resolve().parents[2] / "assets/aion2/star-of-the-stage-female/actor-binding-crash/failed-build.tgz"
        with tarfile.open(archive) as saved:
            blob = saved.extractfile("native/yotei-outfit/actor_binding_hook.bin").read()
        blob = blob.replace(struct.pack("<Q", 0x1122334455667788), struct.pack("<Q", self.machine.ACTOR_STATE))
        self.machine.uc.mem_write(self.machine.ACTOR_CODE, blob)
        self.faults = []
        self.machine.uc.hook_add(UC_HOOK_MEM_READ_PROT, self.record_fault)

    def record_fault(self, uc, access, address, size, value, context):
        self.faults.append((uc.reg_read(UC_X86_REG_RIP), address))
        return False

    def assert_guard_fault(self, address):
        with self.assertRaisesRegex(UcError, "UC_ERR_READ_PROT"):
            self.machine.run_actor()
        self.assertEqual(len(self.faults), 1)
        rip, target = self.faults[0]
        self.assertEqual(target, address)
        self.assertGreaterEqual(rip, self.machine.ACTOR_CODE)
        self.assertLess(rip, self.machine.ACTOR_CODE + 0x600)
        self.assertEqual(self.machine.replace_calls, 0)
        self.assertEqual(self.machine.actor_state().bound, 0)
        print(f"Offline guard fault: RIP={rip:#x}, execute-only read={target:#x}, native replacement calls=0")

    def test_effect_callback_opcode_read_faults_on_execute_only_text(self):
        image = Image(Path(__file__).resolve().parents[3] / "yotei-eboot.bin")
        image_address = self.machine.NOOP - 0x400000
        text = next(segment for segment in image.loads
                    if segment[0] == 1 and segment[3] <= image_address < segment[3] + segment[6])
        self.assertEqual(text[1], 1)  # PF_X only in the actual title ELF.
        self.assertEqual(image.read(image_address, 1), b"\xc3")
        self.machine.uc.mem_protect(self.machine.NOOP & ~0xfff, 0x1000, UC_PROT_EXEC)
        self.assert_guard_fault(self.machine.NOOP)

    def test_component_getter_opcode_read_can_fault_before_effect_check(self):
        machine = self.machine
        component, vtable, getter = 0x1000514000, 0x1000515000, 0x1800000
        machine.uc.mem_map(getter, 0x1000)
        machine.uc.mem_write(getter, b"\xb8\x01\x00\x00\x00\xc3")
        machine.uc.mem_protect(getter, 0x1000, UC_PROT_EXEC)
        machine.q(machine.HERO + 0x288, component)
        machine.q(component, vtable)
        machine.q(vtable + 0x28, getter)
        self.assert_guard_fault(getter)

    def test_idle_callback_does_not_read_execute_only_effect_code(self):
        self.machine.uc.mem_protect(self.machine.NOOP & ~0xfff, 0x1000, UC_PROT_EXEC)
        self.assertEqual(self.machine.run_actor(0).request, 0)
        self.assertEqual(self.faults, [])


class CurrentActorPermissionTests(unittest.TestCase):
    def test_apply_and_restore_execute_getters_without_reading_title_text(self):
        machine = ActorMachine()
        component, vtable, getter = 0x1000514000, 0x1000515000, 0x1800000
        machine.uc.mem_map(getter, 0x1000)
        machine.uc.mem_write(getter, b"\xb8\x01\x00\x00\x00\xc3")
        machine.uc.mem_protect(getter, 0x1000, UC_PROT_EXEC)
        machine.uc.mem_protect(machine.NOOP & ~0xfff, 0x1000, UC_PROT_EXEC)
        machine.q(machine.HERO + 0x288, component)
        machine.q(component, vtable)
        machine.q(vtable + 0x28, getter)
        state = machine.run_actor(1)
        self.assertEqual((state.status, state.bound, state.seen_private), (2, 1, 2))
        state = machine.run_actor(2)
        self.assertEqual((state.status, state.bound, state.restored), (3, 0, 1))
        self.assertEqual(machine.replace_calls, 2)


if __name__ == "__main__":
    unittest.main()

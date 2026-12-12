"""Run the actual model-group hook under x86-64 emulation, not on the PS5.

Engine calls are mocked to check the native call protocol and reversible state
policy. Rendering correctness must still be checked in console screenshots.
"""
import ctypes
import unittest

from test_body_hook import Machine, State


class ModelMachine(Machine):
    SOURCE = 0x80305b8000
    TABLE = 0x80305ba000
    MESH = 0x1023951100
    INFO = 0x80305b9000
    LOCAL = 0x10220d0f80
    EFFECTIVE = 0x1023951160

    def __init__(self):
        super().__init__()
        self.map(0x1023950000, 0x4000)
        self.map(0x10220d0000, 0x4000)
        vtable = self.BASE + 0x1cdc658
        self.map(vtable & ~0xfff, 0x1000)
        function = self.BASE + 0x14211b0
        self.map(function & ~0xfff, 0x1000)
        self.uc.mem_write(function, b"\xc3")
        self.native[function] = self.toggle_group
        self.q(vtable + 0x220, function)
        self.q(self.HERO + 0x30, self.SOURCE)
        self.q(self.HERO + 0x480, self.MESH)
        self.q(self.HERO + 0x5d0, 0)
        self.q(self.MESH, self.HERO)
        self.q(self.MESH + 8, self.INFO)
        self.u(self.MESH + 0x10, 1795)
        self.q(self.SOURCE + 0x90, self.TABLE)
        self.u(self.SOURCE + 0x98, 1224)
        self.u(self.HERO + 0x518, 1224)
        self.q(self.HERO + 0x520, self.LOCAL)
        self.u(self.HERO + 0x530, 1224)
        self.q(self.HERO + 0x538, self.EFFECTIVE)
        self.set_flag(8, 1)
        self.set_flag(10, 0)
        s = self.state()
        s.mode, s.revision = 3, 11
        s.model_hero, s.model_mesh, s.model_info = self.HERO, self.MESH, self.INFO
        s.model_source, s.model_table, s.model_alias = self.SOURCE, self.TABLE, 0
        s.model_local, s.model_effective = self.LOCAL, self.EFFECTIVE
        s.model_bits, s.model_count = 1224, 2
        s.model_preset_loaded, s.model_preset_nodes = 1, 1795
        s.model_preset_flags[10 // 8] |= 1 << (10 % 8)
        for i, index in enumerate((8, 10)):
            s.model_target[i].index = index
            s.model_target[i].normal = 1 if index == 8 else 0
            s.model_target[i].spa = 0 if index == 8 else 1
            s.model_target[i].key = 0x1000 + index
            self.q(self.TABLE + index * 0x68, 0x1000 + index)
        self.uc.mem_write(self.STATE, bytes(s))
        self.fail_index = None

    def flag(self, index):
        return (self.uc.mem_read(self.LOCAL + index // 8, 1)[0] >> (index % 8)) & 1

    def set_flag(self, index, value):
        address = self.LOCAL + index // 8
        byte = self.uc.mem_read(address, 1)[0]
        byte = (byte & ~(1 << (index % 8))) | (value << (index % 8))
        self.uc.mem_write(address, bytes([byte]))

    def toggle_group(self, hero, index, *_):
        assert hero == self.HERO and index in (8, 10)
        if index == self.fail_index:
            self.events.append(f"group_rejected:{index}")
            return self.flag(index)
        value = 1 - self.flag(index)
        self.set_flag(index, value)
        self.events.append(f"native_group:{index}:{value}")
        return value


class ModelHookTests(unittest.TestCase):
    def test_size_chord_queues_once_and_consumes_without_native_group_calls(self):
        m = ModelMachine()
        s = m.state(); s.torso_enabled = 1
        m.uc.mem_write(m.STATE, bytes(s))
        for _ in range(5):
            s = m.sample(0x404)
        self.assertEqual(s.torso_request, 1)
        self.assertEqual(m.uc.mem_read(m.PAD, 4), b"\0" * 4)
        self.assertEqual(m.events, [])
        m.sample()
        s = m.state(); s.torso_ack = 1
        m.uc.mem_write(m.STATE, bytes(s))
        self.assertEqual(m.sample(0x404).torso_request, 2)

    def test_size_request_not_stacked_while_pending(self):
        m = ModelMachine()
        s = m.state(); s.torso_enabled = 1
        m.uc.mem_write(m.STATE, bytes(s))
        m.sample(0x404); m.sample()
        self.assertEqual(m.sample(0x404).torso_request, 1)

    def test_size_chord_disabled_and_individual_buttons_are_forwarded(self):
        m = ModelMachine()
        m.sample(0x404)
        self.assertEqual(int.from_bytes(m.uc.mem_read(m.PAD,4),"little"), 0x404)
        s = m.state(); s.torso_enabled = 1
        m.uc.mem_write(m.STATE, bytes(s))
        for buttons in (0x400, 0x4):
            s = m.sample(buttons)
            self.assertEqual(s.torso_request, 0)
            self.assertEqual(int.from_bytes(m.uc.mem_read(m.PAD,4),"little"), buttons)

    def test_size_chord_priority_prevents_simultaneous_spa_toggle(self):
        m = ModelMachine()
        s = m.state(); s.torso_enabled = 1
        m.uc.mem_write(m.STATE, bytes(s))
        s = m.sample(0x424)
        self.assertEqual(s.torso_request, 1)
        self.assertEqual(m.events, [])
        self.assertEqual(int.from_bytes(m.uc.mem_read(m.PAD,4),"little"),0)

    def test_native_apply_and_restore_only_selected_groups(self):
        m = ModelMachine()
        s = m.sample(0x24)
        self.assertEqual((s.model_active, s.active), (1, 1))
        self.assertEqual(m.events, ["native_group:8:0", "native_group:10:1"])
        m.sample()
        s = m.sample(0x24)
        self.assertEqual((s.model_active, s.active), (0, 0))
        self.assertEqual((m.flag(8), m.flag(10)), (1, 0))

    def test_held_chord_does_not_repeat(self):
        m = ModelMachine()
        for _ in range(5):
            m.sample(0x24)
        self.assertEqual(m.state().toggles, 1)
        self.assertEqual(len(m.events), 2)

    def test_activation_saves_current_outfit_instead_of_old_baseline(self):
        m = ModelMachine()
        m.set_flag(8, 0)
        s = m.sample(0x24)
        self.assertEqual((s.model_active, s.model_status), (1, 2))
        self.assertEqual(m.events, ["native_group:10:1"])
        m.sample()
        m.sample(0x24)
        self.assertEqual((m.flag(8), m.flag(10)), (0, 0))

    def test_partial_apply_rolls_back_prior_group(self):
        m = ModelMachine()
        m.fail_index = 10
        s = m.sample(0x24)
        self.assertEqual((s.model_active, s.active), (0, 0))
        self.assertEqual((m.flag(8), m.flag(10)), (1, 0))
        self.assertIn("native_group:8:1", m.events)

    def test_changed_descriptor_key_refuses_native_calls(self):
        m = ModelMachine()
        m.q(m.TABLE + 8 * 0x68, 123)
        s = m.sample(0x24)
        self.assertEqual((s.mode, s.model_active, s.model_preset_loaded), (0, 0, 0))
        self.assertEqual(m.events, [])

    def test_off_command_restores_before_disarming(self):
        m = ModelMachine()
        m.sample(0x24)
        m.u(m.STATE + State.command.offset, 1)
        s = m.sample()
        self.assertEqual((s.mode, s.model_active, s.active, s.command), (0, 0, 0, 0))
        self.assertEqual((m.flag(8), m.flag(10)), (1, 0))

    def test_native_scene_preserves_baseline_then_restores_complete_outfit(self):
        m = ModelMachine()
        m.sample(0x24)
        m.u(m.BASE + 0x50927c0, 1)
        s = m.sample()
        self.assertEqual((s.mode, s.model_active, s.model_native_wait), (3, 1, 1))
        self.assertEqual(len(m.events), 2)
        m.set_flag(8, 1)
        m.u(m.BASE + 0x50927c0, 0)
        s = m.sample()
        self.assertEqual((s.model_active, s.active, s.model_status), (0, 0, 10))
        self.assertEqual((m.flag(8), m.flag(10)), (1, 0))

    def test_partial_native_reset_does_not_leave_other_groups_in_spa_state(self):
        m = ModelMachine()
        m.sample(0x24)
        m.set_flag(8, 1)
        s = m.sample()
        self.assertEqual((s.mode, s.model_active), (3, 0))
        self.assertEqual((m.flag(8), m.flag(10)), (1, 0))
        self.assertEqual(m.events[-1], "native_group:10:0")

    def test_repeated_toggle_after_partial_reset_never_captures_mask_only_baseline(self):
        m = ModelMachine()
        m.sample(0x24)
        m.set_flag(8, 1)
        m.sample()
        s = m.sample(0x24)
        self.assertEqual((s.active, s.model_count), (1, 2))
        m.sample()
        m.sample(0x24)
        self.assertEqual((m.flag(8), m.flag(10)), (1, 0))

    def test_off_command_during_cutscene_remains_pending_until_restoration(self):
        m = ModelMachine()
        m.sample(0x24)
        m.u(m.BASE + 0x50927c0, 1)
        m.u(m.STATE + State.command.offset, 1)
        s = m.sample()
        self.assertEqual((s.command, s.model_active, s.mode), (1, 1, 3))
        self.assertEqual(len(m.events), 2)
        m.u(m.BASE + 0x50927c0, 0)
        s = m.sample()
        self.assertEqual((s.command, s.model_active, s.mode), (0, 0, 0))
        self.assertEqual((m.flag(8), m.flag(10)), (1, 0))

    def test_temporary_cutscene_source_change_does_not_erase_saved_baseline(self):
        m = ModelMachine()
        m.sample(0x24)
        m.u(m.BASE + 0x50927c0, 1)
        m.q(m.HERO + 0x30, 0)
        s = m.sample()
        self.assertEqual((s.model_active, s.model_count, s.model_preset_loaded), (1, 2, 1))
        m.q(m.HERO + 0x30, m.SOURCE)
        m.u(m.BASE + 0x50927c0, 0)
        s = m.sample()
        self.assertEqual((s.active, s.model_status), (0, 10))
        self.assertEqual((m.flag(8), m.flag(10)), (1, 0))

    def test_toggle_chord_is_consumed_only_when_armed(self):
        m = ModelMachine()
        m.sample(0x24)
        self.assertEqual(m.readu(m.PAD), 0)
        m.u(m.STATE + State.mode.offset, 0)
        m.sample(0x24)
        self.assertEqual(m.readu(m.PAD), 0x24)

    def test_old_down_hotkey_is_not_a_toggle(self):
        m = ModelMachine()
        s = m.sample(0x44)
        self.assertEqual((s.active, s.toggles), (0, 0))
        self.assertEqual(m.readu(m.PAD), 0x44)
        self.assertEqual(m.events, [])

    def test_death_while_inactive_invalidates_for_resident_rearm(self):
        m = ModelMachine()
        m.q(m.BASE + 0x53c4308, 0)
        s = m.sample()
        self.assertEqual((s.mode, s.model_active, s.model_preset_loaded), (0, 0, 0))
        self.assertEqual(m.events, [])

    def test_respawn_replaces_source_without_changing_hero_pointer(self):
        m = ModelMachine()
        source = m.SOURCE + 0x4000
        m.q(source + 0x90, m.TABLE)
        m.u(source + 0x98, 1224)
        m.q(m.HERO + 0x30, source)
        s = m.sample()
        self.assertEqual((s.mode, s.model_preset_loaded), (0, 0))
        # The resident watcher re-resolves the live source and reloads the
        # already-verified preset, without restarting the game/loader payload.
        s.model_source, s.mode, s.model_preset_loaded = source, 3, 1
        m.uc.mem_write(m.STATE, bytes(s))
        s = m.sample(0x24)
        self.assertEqual((s.model_active, s.active), (1, 1))

    def test_respawn_replaces_effective_buffer_without_changing_hero(self):
        m = ModelMachine()
        m.q(m.HERO + 0x538, m.EFFECTIVE + 0x1000)
        s = m.sample()
        self.assertEqual((s.mode, s.model_preset_loaded), (0, 0))
        self.assertEqual(m.events, [])

    def test_death_while_active_never_restores_to_invalid_hero(self):
        m = ModelMachine()
        m.sample(0x24)
        before = len(m.events)
        m.q(m.BASE + 0x53c4308, 0)
        s = m.sample()
        self.assertEqual((s.mode, s.active, s.model_active, s.model_count), (0, 0, 0, 0))
        self.assertEqual(len(m.events), before)


if __name__ == "__main__":
    unittest.main()

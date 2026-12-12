"""Decode the observed Yotei gear-mask naming routine without executing the ELF."""
import argparse
from pathlib import Path
import struct

from capstone import Cs, CS_ARCH_X86, CS_MODE_64
from capstone.x86_const import X86_OP_IMM, X86_OP_MEM, X86_OP_REG, X86_REG_RIP


class Image:
    def __init__(self, path):
        self.data = path.read_bytes()
        if self.data[:6] != b"\x7fELF\x02\x01":
            raise ValueError("expected a little-endian ELF64")
        phoff = struct.unpack_from("<Q", self.data, 32)[0]
        size, count = struct.unpack_from("<HH", self.data, 54)
        self.loads = [struct.unpack_from("<IIQQQQQQ", self.data, phoff + i * size) for i in range(count)]

    def read(self, address, size):
        for segment in self.loads:
            if segment[0] == 1 and segment[3] <= address and address + size <= segment[3] + segment[5]:
                off = segment[2] + address - segment[3]
                raw = self.data[off:off + size]
                if len(raw) == size:
                    return raw
        raise ValueError(f"unmapped file address {address:#x}")


def gear_name(image, value, start=0xf818a0, size=0x359):
    decoder = Cs(CS_ARCH_X86, CS_MODE_64)
    decoder.detail = True
    code = {i.address: i for i in decoder.disasm(image.read(start, size), start)}
    regs = {"rdi": value & 0xffffffff, "rax": 0, "rcx": 0}

    def register(ins, number):
        return {"edi": "rdi", "eax": "rax", "ecx": "rcx"}.get(ins.reg_name(number), ins.reg_name(number))

    def operand(ins, op):
        if op.type == X86_OP_IMM:
            return op.imm
        if op.type == X86_OP_REG:
            return regs[register(ins, op.reg)]
        raise ValueError(f"unexpected operand in {ins.mnemonic}")

    address, a, b = start, 0, 0
    for _ in range(100):
        ins = code[address]
        address += ins.size
        ops = ins.operands
        if ins.mnemonic == "cmp":
            a, b = (operand(ins, op) & 0xffffffff for op in ops)
        elif ins.mnemonic in ("jle", "jg", "ja", "je", "jne"):
            signed_a = a - 0x100000000 if a & 0x80000000 else a
            signed_b = b - 0x100000000 if b & 0x80000000 else b
            condition = {"jle": signed_a <= signed_b, "jg": signed_a > signed_b,
                         "ja": a > b, "je": a == b, "jne": a != b}[ins.mnemonic]
            if condition:
                address = operand(ins, ops[0])
        elif ins.mnemonic == "jmp":
            address = operand(ins, ops[0])
        elif ins.mnemonic == "lea":
            mem = ops[1].mem
            if mem.base != X86_REG_RIP:
                raise ValueError("unexpected non-RIP lea")
            regs[register(ins, ops[0].reg)] = address + mem.disp
        elif ins.mnemonic == "mov":
            regs[register(ins, ops[0].reg)] = operand(ins, ops[1])
        elif ins.mnemonic == "movsxd" and ops[1].type == X86_OP_MEM:
            mem = ops[1].mem
            target = regs[register(ins, mem.base)] + regs[register(ins, mem.index)] * mem.scale + mem.disp
            regs[register(ins, ops[0].reg)] = struct.unpack("<i", image.read(target, 4))[0]
        elif ins.mnemonic == "add":
            name = register(ins, ops[0].reg)
            regs[name] += operand(ins, ops[1])
        elif ins.mnemonic == "ret":
            return image.read(regs["rax"], 128).split(b"\0", 1)[0].decode("ascii")
        else:
            raise ValueError(f"unsupported naming instruction {ins.mnemonic} at {ins.address:#x}")
    raise ValueError("naming routine did not return")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    args = parser.parse_args()
    image = Image(args.elf)
    for bit in range(28):
        value = 1 << bit
        print(f"kind={bit:2d} mask={value:#010x} name={gear_name(image, value)}")
    for value in (0x70, 0xf800, 0x1fff800, 0x0fffffff):
        print(f"compound={value:#010x} name={gear_name(image, value)}")

"""Check that the freestanding control blob remains relocatable as a flat image."""
import argparse
from pathlib import Path
import struct

from capstone import Cs, CS_ARCH_X86, CS_MODE_64, CS_GRP_CALL, CS_GRP_JUMP
from capstone.x86_const import X86_OP_IMM, X86_OP_MEM, X86_REG_RIP


def validate(data):
    if not 0 < len(data) <= 0x1000:
        raise ValueError("hook must fit its 4-KiB code slot")
    marker = struct.pack("<Q", 0x1122334455667788)
    if data.count(marker) != 1:
        raise ValueError("expected exactly one opaque state-pointer placeholder")
    decoder = Cs(CS_ARCH_X86, CS_MODE_64)
    decoder.detail = True
    decoded = list(decoder.disasm(data, 0))
    if sum(instruction.size for instruction in decoded) != len(data):
        raise ValueError("hook contains undecodable bytes")
    boundaries = {instruction.address for instruction in decoded}
    for instruction in decoded:
        for operand in instruction.operands:
            if operand.type == X86_OP_MEM and operand.mem.base == X86_REG_RIP:
                target = instruction.address + instruction.size + operand.mem.disp
                if not 0 <= target < len(data):
                    raise ValueError(f"external RIP-relative data at {instruction.address:#x}")
            if operand.type == X86_OP_IMM:
                if instruction.group(CS_GRP_CALL) or instruction.group(CS_GRP_JUMP):
                    if operand.imm not in boundaries:
                        raise ValueError(f"external or misaligned direct branch at {instruction.address:#x}")
                elif 0x1122334455667788 < operand.imm < 0x1122334455668788:
                    raise ValueError("compiler folded a state-field address into an unpatched absolute pointer")
    return len(decoded)


def validate_native_filter(data):
    native = struct.pack("<Q", 0xb8e14e33aa481ee4)
    private = struct.pack("<Q", 0x3154494654554f59)
    if data.count(native) != 1 or private in data:
        raise ValueError("constructor must retain the observed native mesh-filter argument")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("blob", type=Path)
    parser.add_argument("--legacy-filter", action="store_true")
    parser.add_argument("--max-bytes",type=lambda value:int(value,0),default=0x1000)
    args = parser.parse_args()
    data = args.blob.read_bytes()
    if len(data)>args.max_bytes:
        parser.error("hook exceeds the requested scratch-slot size")
    count = validate(data)
    if args.legacy_filter:
        validate_native_filter(data)
    print(f"Control blob verified: {len(data)} bytes, {count} instructions, one state relocation, internal relative branches")

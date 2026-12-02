#!/usr/bin/env python3
"""Write the table of contents of the API Service paths.

The state entries are read from the linked firmware ELF, between the symbols
g_apiservice_state_start and g_apiservice_state_end. Each state is listed
under "get" if get_fn is not NULL, and under "set" if set_fn is not NULL.

The command entries are read between g_apiservice_cmd_start and
g_apiservice_cmd_end. Each command is listed under "cmd" with its argument
type and result type.

The contract entries are read between g_apiservice_contract_start and
g_apiservice_contract_end. Each contract is listed under "contracts" with its
namespace, ID, version and whether it is trusted-write.

The ELF is read with readelf, so only the Python standard library is needed.
The ELF is assumed to be little-endian, as the firmware target is.

Usage: create-apiservice-toc.py <readelf> <elf> <output.yaml>
"""

import re
import subprocess
import sys

STATE_START_SYMBOL = "g_apiservice_state_start"
STATE_END_SYMBOL = "g_apiservice_state_end"
CMD_START_SYMBOL = "g_apiservice_cmd_start"
CMD_END_SYMBOL = "g_apiservice_cmd_end"
CONTRACT_START_SYMBOL = "g_apiservice_contract_start"
CONTRACT_END_SYMBOL = "g_apiservice_contract_end"

# apiservice_state_entry_t: path, path_len, type, get_fn, set_fn, ctx.
# Every field takes one pointer-sized slot. The size and the field offsets are
# checked by _Static_asserts in src/apiservice/apiservice_registry.c.
STATE_ENTRY_FIELDS = 6
FIELD_PATH = 0
FIELD_PATH_LEN = 1
FIELD_TYPE = 2
FIELD_GET_FN = 3
FIELD_SET_FN = 4

# apiservice_cmd_entry_t: path, path_len, arg_type and result_type, cmd_fn.
# arg_type and result_type are the first two bytes of slot 2, every other
# field takes one pointer-sized slot. Checked by _Static_asserts in
# src/apiservice/apiservice_registry.c.
CMD_ENTRY_FIELDS = 4
FIELD_ARG_RESULT_TYPE = 2

# apiservice_contract_entry_t: ns, ns_len, id, id_len, then major, minor and
# flags in the first three bytes of slot 4. Checked by _Static_asserts in
# src/apiservice/apiservice_registry.c.
CONTRACT_ENTRY_FIELDS = 5
FIELD_NS = 0
FIELD_NS_LEN = 1
FIELD_ID = 2
FIELD_ID_LEN = 3
FIELD_VERSION_FLAGS = 4

# APISERVICE_TRUSTED_WRITE
TRUSTED_WRITE = 0x01

# APISERVICE_CMD_NONE: a command without an argument or without a result.
CMD_NONE = 0xff

# Width of the hex columns in a line of "readelf -x": four groups of 8 digits.
HEX_AREA_WIDTH = 35

# Type codes, see "Value encoding" in docs/protocol/common/apiservice.md.
TYPE_NAMES = {
    0x00: "null",
    0x01: "bool",
    0x10: "u8",
    0x11: "i8",
    0x12: "u16",
    0x13: "i16",
    0x14: "u32",
    0x15: "i32",
    0x16: "u64",
    0x17: "i64",
    0x20: "string",
    0x21: "bytes",
}


class TocError(Exception):
    pass


def run_readelf(readelf, args, elf):
    result = subprocess.run([readelf, *args, elf], capture_output=True,
                            text=True, check=False)
    if result.returncode != 0:
        raise TocError(f"{readelf} {' '.join(args)} failed: "
                       f"{result.stderr.strip()}")
    return result.stdout


def read_pointer_size(readelf, elf):
    """Return the pointer size of the ELF."""
    header = run_readelf(readelf, ["-h", "-W"], elf)
    elf_class = re.search(r"^\s*Class:\s*(\S+)", header, re.MULTILINE)
    if not elf_class:
        raise TocError("cannot read the ELF class")
    pointer_size = {"ELF32": 4, "ELF64": 8}.get(elf_class.group(1))
    if pointer_size is None:
        raise TocError(f"unknown ELF class {elf_class.group(1)}")
    return pointer_size


def read_symbols(readelf, elf, names):
    """Return a dict from symbol name to address for the given names."""
    symbols = {}
    for line in run_readelf(readelf, ["-s", "-W"], elf).splitlines():
        fields = line.split()
        if len(fields) >= 8 and fields[7] in names:
            symbols[fields[7]] = int(fields[1], 16)
    missing = sorted(set(names) - set(symbols))
    if missing:
        raise TocError(f"symbol not found: {', '.join(missing)}")
    return symbols


def read_sections(readelf, elf):
    """Return a list of (name, address, size) for sections with contents."""
    pattern = re.compile(r"^\s*\[\s*\d+\]\s+(\S+)\s+PROGBITS\s+([0-9a-f]+)\s+"
                         r"[0-9a-f]+\s+([0-9a-f]+)\s")
    sections = []
    for line in run_readelf(readelf, ["-S", "-W"], elf).splitlines():
        match = pattern.match(line)
        if match:
            address = int(match.group(2), 16)
            size = int(match.group(3), 16)
            if address != 0 and size != 0:
                sections.append((match.group(1), address, size))
    return sections


class Memory:
    """The contents of the ELF sections, read on demand."""

    def __init__(self, readelf, elf):
        self.readelf = readelf
        self.elf = elf
        self.sections = read_sections(readelf, elf)
        self.contents = {}

    def read(self, address, length):
        for name, start, size in self.sections:
            if start <= address and address + length <= start + size:
                data = self._section(name, start)
                return data[address - start:address - start + length]
        raise TocError(f"address 0x{address:08x} is not in a section "
                       "with contents")

    def _section(self, name, start):
        if name not in self.contents:
            dump = run_readelf(self.readelf, ["-x", name], self.elf)
            data = bytearray()
            for line in dump.splitlines():
                # "  0xa0000c70 00000000 61707000                   ....app."
                # The hex area is 35 characters wide, the ASCII text follows.
                match = re.match(r"^\s*0x([0-9a-f]+) ", line)
                if not match:
                    continue
                if int(match.group(1), 16) != start + len(data):
                    raise TocError(f"unexpected hex dump of section {name}")
                hex_area = line[match.end():match.end() + HEX_AREA_WIDTH]
                data += bytes.fromhex(hex_area.replace(" ", ""))
            self.contents[name] = bytes(data)
        return self.contents[name]


def read_table(readelf, elf, memory, pointer_size, start_symbol, end_symbol,
               fields, kind):
    """Return the bytes of one entry table and the size of an entry."""
    symbols = read_symbols(readelf, elf, [start_symbol, end_symbol])
    start = symbols[start_symbol]
    end = symbols[end_symbol]

    entry_size = fields * pointer_size
    if end < start or (end - start) % entry_size != 0:
        raise TocError(f"the {kind} entry table is {end - start} bytes, which "
                       f"is not a multiple of the entry size {entry_size}")

    table = memory.read(start, end - start) if end > start else b""
    return table, entry_size


def read_entries(readelf, elf):
    """Return (states, commands, contracts).

    states is a list of (path, type name, has get, has set), commands a list
    of (path, argument type name, result type name), contracts a list of
    (namespace, ID, major, minor, trusted-write)."""
    pointer_size = read_pointer_size(readelf, elf)
    memory = Memory(readelf, elf)

    def field(table, offset, index):
        begin = offset + index * pointer_size
        return int.from_bytes(table[begin:begin + pointer_size], "little")

    def path_of(table, offset):
        path_len = field(table, offset, FIELD_PATH_LEN)
        return memory.read(field(table, offset, FIELD_PATH),
                           path_len).decode("ascii")

    table, entry_size = read_table(readelf, elf, memory, pointer_size,
                                   STATE_START_SYMBOL, STATE_END_SYMBOL,
                                   STATE_ENTRY_FIELDS, "state")
    states = []
    for offset in range(0, len(table), entry_size):
        path = path_of(table, offset)
        # type is a uint8_t at the start of its slot.
        type_offset = offset + FIELD_TYPE * pointer_size
        type_code = table[type_offset]
        if type_code not in TYPE_NAMES:
            raise TocError(f"path '{path}' has unknown type code "
                           f"0x{type_code:02x}")
        states.append((path, TYPE_NAMES[type_code],
                       field(table, offset, FIELD_GET_FN) != 0,
                       field(table, offset, FIELD_SET_FN) != 0))

    table, entry_size = read_table(readelf, elf, memory, pointer_size,
                                   CMD_START_SYMBOL, CMD_END_SYMBOL,
                                   CMD_ENTRY_FIELDS, "command")
    commands = []
    for offset in range(0, len(table), entry_size):
        path = path_of(table, offset)
        # arg_type and result_type are two uint8_t at the start of their slot.
        type_offset = offset + FIELD_ARG_RESULT_TYPE * pointer_size
        names = []
        for name, code in (("argument", table[type_offset]),
                           ("result", table[type_offset + 1])):
            if code == CMD_NONE:
                names.append("none")
            elif code in TYPE_NAMES:
                names.append(TYPE_NAMES[code])
            else:
                raise TocError(f"command '{path}' has unknown {name} type "
                               f"code 0x{code:02x}")
        commands.append((path, names[0], names[1]))

    table, entry_size = read_table(readelf, elf, memory, pointer_size,
                                   CONTRACT_START_SYMBOL, CONTRACT_END_SYMBOL,
                                   CONTRACT_ENTRY_FIELDS, "contract")
    contracts = []
    for offset in range(0, len(table), entry_size):
        namespace = memory.read(field(table, offset, FIELD_NS),
                                field(table, offset, FIELD_NS_LEN)
                                ).decode("ascii")
        contract_id = memory.read(field(table, offset, FIELD_ID),
                                  field(table, offset, FIELD_ID_LEN)
                                  ).decode("ascii")
        version_offset = offset + FIELD_VERSION_FLAGS * pointer_size
        major, minor, flags = table[version_offset:version_offset + 3]
        contracts.append((namespace, contract_id, major, minor,
                          bool(flags & TRUSTED_WRITE)))
    return states, commands, contracts


def format_operation(name, entries):
    if not entries:
        return f"{name}: []\n"
    lines = [f"{name}:"]
    # Paths only hold [A-Za-z0-9_.], and '.' sorts first in ASCII.
    for path, type_name in sorted(entries):
        lines.append(f'  - path: "{path}"')
        lines.append(f'    type: "{type_name}"')
    return "\n".join(lines) + "\n"


def format_commands(commands):
    if not commands:
        return "cmd: []\n"
    lines = ["cmd:"]
    # Paths only hold [A-Za-z0-9_.], and '.' sorts first in ASCII.
    for path, arg, result in sorted(commands):
        lines.append(f'  - path: "{path}"')
        lines.append(f'    arg: "{arg}"')
        lines.append(f'    result: "{result}"')
    return "\n".join(lines) + "\n"


def format_contracts(contracts):
    if not contracts:
        return "contracts: []\n"
    lines = ["contracts:"]
    for namespace, contract_id, major, minor, trusted_write in sorted(
            contracts):
        lines.append(f'  - namespace: "{namespace}"')
        lines.append(f'    id: "{contract_id}"')
        lines.append(f'    version: "{major}.{minor}"')
        lines.append(f'    trusted_write: {"true" if trusted_write else "false"}')
    return "\n".join(lines) + "\n"


def format_toc(states, commands, contracts):
    get = [(path, type_name) for path, type_name, has_get, _ in states
           if has_get]
    set_ = [(path, type_name) for path, type_name, _, has_set in states
            if has_set]
    return (format_contracts(contracts) + "\n" +
            format_operation("get", get) + "\n" +
            format_operation("set", set_) + "\n" +
            format_commands(commands))


def main(argv):
    if len(argv) != 4:
        print(f"usage: {argv[0]} <readelf> <elf> <output.yaml>",
              file=sys.stderr)
        return 2
    readelf, elf, output = argv[1:]
    try:
        states, commands, contracts = read_entries(readelf, elf)
    except (TocError, UnicodeDecodeError, OSError) as error:
        print(f"error: API Service toc: {error}", file=sys.stderr)
        return 1
    with open(output, "w", encoding="ascii") as file:
        file.write(format_toc(states, commands, contracts))
    print(f"API Service toc: {len(contracts)} contracts, {len(states)} states "
          f"and {len(commands)} commands written to {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))

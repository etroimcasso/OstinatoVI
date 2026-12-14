#!/usr/bin/env python3
"""Place the calls whose returns lie on the stack the battle runs on.

Port-time tooling (NOT a build/CI dependency), read by parse_rom_regions.py.

The battle's equipment refresh of a party slot with no character record reads the
record below the first record, whose bytes in the shipped game are the stack the
battle runs on. Twelve calls leave their returns there: FieldMain's call of ExecBattle
(field/reset.asm:127), ExecBattle's call of the battle (field/battle.asm:80),
BattleMain's call of InitBattle (battle/battle_main.asm:64) and InitChars's call of
UpdateEquip (:6215) at a battle's start; BattleLoop's call of UpdateCharProp (:74)
and UpdateCharProp's call of UpdateEquip (:5623) at a loop step; at the wrap-up
BattleLoop's call of CheckBattleEnd (:113), WinBattle's call of the wrap-up (:15296)
and LoseBattle's (:15592), the wrap-up refreshing through UpdateCharProp's call of
UpdateEquip again; and, as the frame's work leaves them below the first record,
RandA's call of MultAB (:12399), BtlGfx_02's call of the menu queue update
(btlgfx/btlgfx_main.asm:481) and that update's second call of _c102b2 (:513).

Each call is assembled from the source together with the instructions before it
in its routine, and must occur exactly once in the bank the linker loads its code
into; its region is the call instruction itself, whose place gives the return the
call leaves. A routine that calls the same target more than once names the call
it means by its place among them. A call into the battle program or the graphics
program names its target by the address the listing's local label states; a load
from the random number table names the table by the place its bytes take in their
bank, and a store into the graphics program's memory names it by the graphics
program's memory map. ExecBattle, in field code the listing gives no addresses for,
is placed by its own call of the battle, the four calls before that in its body
putting its entry twelve bytes earlier.

The places are the English build's: the Japanese build's field and battle code
lie elsewhere by amounts only an assembler works out, so no Japanese row is
emitted.

Structural guarantees, hard-errored:
  * every instruction in a call's window is one this reader assembles, with an
    operand it can resolve, and the window ends at the named call;
  * every assembled window occurs exactly once in its bank;
  * a window whose first instruction carries the listing's local label sits at
    the address that label states.

Python 3 standard library only; targets 3.9+.
"""

from __future__ import annotations

import os
import re

import common
from common import ParseError

JSR_LENGTH = 3
JSL_LENGTH = 4

# A label on its own: `Name:` or `::Name:` (exported).
_RE_LABEL = re.compile(r"^:{0,2}([A-Za-z_][A-Za-z0-9_]*):$")
# The listing's local label giving an instruction's address in its bank, and an
# anonymous label (`:`), before the instruction on the same line.
_RE_LOCAL = re.compile(r"^@([0-9a-fA-F]{4}):\s*(.*)$")
_RE_ANONYMOUS = re.compile(r"^:\s+(.*)$")
_RE_INSTRUCTION = re.compile(r"^([a-z][a-z0-9_]*)(?:\s+(.*))?$")

# The macros a window may hold, as the instructions they expand to
# (include/macros.inc): the register widths set.
_MACROS = {
    "shortai": [("sep", "#$30")],
    "shorti": [("sep", "#$10")],
}

# Opcodes by mnemonic and operand shape: the instructions the twelve windows hold.
_OPCODES = {
    ("php", "implied"): 0x08,
    ("phb", "implied"): 0x8B,
    ("phd", "implied"): 0x0B,
    ("pha", "implied"): 0x48,
    ("phx", "implied"): 0xDA,
    ("plb", "implied"): 0xAB,
    ("xba", "implied"): 0xEB,
    ("txa", "implied"): 0x8A,
    ("lda", "imm8"): 0xA9,
    ("lda", "dp"): 0xA5,
    ("lda", "abs"): 0xAD,
    ("lda", "abs,x"): 0xBD,
    ("lda", "long,x"): 0xBF,
    ("ldx", "dp"): 0xA6,
    ("ldx", "abs"): 0xAE,
    ("sta", "dp"): 0x85,
    ("sta", "abs"): 0x8D,
    ("sta", "abs,y"): 0x99,
    ("stx", "abs"): 0x8E,
    ("stz", "dp"): 0x64,
    ("inc", "dp"): 0xE6,
    ("tsb", "abs"): 0x0C,
    ("trb", "dp"): 0x14,
    ("sep", "imm8"): 0xE2,
    ("jsr", "label"): 0x20,
    ("jsl", "label"): 0x22,
}

_RE_HEX = r"\$([0-9a-fA-F]+)"

# The loads and stores whose operand may name a cell of a memory map.
_CELL_ACCESSES = ("lda", "ldx", "sta", "stx", "stz")


class CallSite(object):
    """One call whose return the battle's stack holds."""

    def __init__(self, asset, path, routine, call, target, before, segment, nth=1):
        self.asset = asset        # the RomAsset enumerator its row takes
        self.path = path          # the source file, under the source root
        self.routine = routine    # the label the walk starts at
        self.call = call          # "jsr" or "jsl"
        self.target = target      # the label the call names
        self.before = before      # how many instructions before the call the window holds
        self.segment = segment    # the segment its code is linked into
        self.nth = nth            # which of the routine's calls of the target, from 1


# The twelve calls: the start's four, the loop step's two and the wrap-up's three, each
# group in the order the stack holds their returns from the top down; then the run
# roll's call and the two calls a menu's opening makes.
CALL_SITES = (
    CallSite("FIELD_MAIN_EXEC_BATTLE_CALL", "src/field/reset.asm", "FieldMain",
             "jsr", "ExecBattle", 1, "field_code"),
    CallSite("EXEC_BATTLE_BATTLE_CALL", "src/field/battle.asm", "ExecBattle",
             "jsl", "Battle_ext", 9, "field_code"),
    CallSite("BATTLE_MAIN_INIT_BATTLE_CALL", "src/battle/battle_main.asm", "BattleMain",
             "jsr", "InitBattle", 6, "battle_code"),
    CallSite("INIT_CHARS_UPDATE_EQUIP_CALL", "src/battle/battle_main.asm", "InitChars",
             "jsl", "UpdateEquip", 3, "battle_code"),
    CallSite("BATTLE_LOOP_UPDATE_CHAR_PROP_CALL", "src/battle/battle_main.asm", "BattleLoop",
             "jsr", "UpdateCharProp", 2, "battle_code"),
    CallSite("UPDATE_CHAR_PROP_UPDATE_EQUIP_CALL", "src/battle/battle_main.asm", "UpdateCharProp",
             "jsl", "UpdateEquip", 4, "battle_code"),
    CallSite("BATTLE_LOOP_CHECK_BATTLE_END_CALL", "src/battle/battle_main.asm", "BattleLoop",
             "jsr", "CheckBattleEnd", 2, "battle_code"),
    CallSite("WIN_BATTLE_WRAP_UP_CALL", "src/battle/battle_main.asm", "WinBattle",
             "jsr", "_c24903", 2, "battle_code"),
    CallSite("LOSE_BATTLE_WRAP_UP_CALL", "src/battle/battle_main.asm", "LoseBattle",
             "jsr", "_c24903", 2, "battle_code"),
    CallSite("RAND_A_MULT_AB_CALL", "src/battle/battle_main.asm", "RandA",
             "jsr", "MultAB", 8, "battle_code"),
    CallSite("BTL_GFX_02_MENU_QUEUE_CALL", "src/btlgfx/btlgfx_main.asm", "BtlGfx_02",
             "jsr", "_c10286", 2, "btlgfx_code"),
    CallSite("MENU_QUEUE_UPDATE_SLOT_CALL", "src/btlgfx/btlgfx_main.asm", "_c10286",
             "jsr", "_c102b2", 2, "btlgfx_code", nth=2),
)

# The graphics program's memory map, which names the cells its code stores into.
BTLGFX_RAM_PATH = "src/btlgfx/btlgfx_ram.inc"



def _read_lines(path):
    with open(path, "r", encoding="utf-8") as fh:
        return fh.readlines()


def _code_of(raw):
    code, _comment = common.strip_comment(raw)
    return code.strip()


def window(path, lines, site):
    """The site's call and the `before` instructions ahead of it in its routine, as a
    list of (lineno, local_address or None, mnemonic, operand), macros expanded; the
    walk passes labels and directives by and stops at the site's nth call of its
    target. A directive carrying a local label (`@5d57:  .a8`) emits no bytes, so its
    address is the next instruction's."""
    seen = []
    inside = False
    address_ahead = None
    calls = 0
    for idx, raw in enumerate(lines):
        lineno = idx + 1
        code = _code_of(raw)
        if not code:
            continue
        label = _RE_LABEL.match(code)
        if label is not None:
            if label.group(1) == site.routine:
                inside = True
            continue
        if code.startswith(".proc "):
            if code.split()[1] == site.routine:
                inside = True
            continue
        if not inside or code.startswith("."):
            continue
        address, address_ahead = address_ahead, None
        local = _RE_LOCAL.match(code)
        if local is not None:
            address = int(local.group(1), 16)
            code = local.group(2).strip()
            if code.startswith("."):
                address_ahead = address
                continue
        anonymous = _RE_ANONYMOUS.match(code)
        if anonymous is not None:
            code = anonymous.group(1).strip()
        if not code:
            continue
        instruction = _RE_INSTRUCTION.match(code)
        if instruction is None:
            raise ParseError(path, lineno, "'{}' is not an instruction".format(code))
        mnemonic, operand = instruction.group(1), (instruction.group(2) or "").strip()
        expanded = _MACROS.get(mnemonic, [(mnemonic, operand)])
        for at, (inner_mnemonic, inner_operand) in enumerate(expanded):
            seen.append((lineno, address if at == 0 else None, inner_mnemonic, inner_operand))
        if mnemonic == site.call and operand == site.target:
            calls += 1
            if calls < site.nth:
                continue
            if len(seen) <= site.before:
                raise ParseError(path, lineno, "{} {} has only {} instructions before it in {}"
                                 .format(site.call, site.target, len(seen) - 1, site.routine))
            return seen[-(site.before + 1):]
    if not inside:
        raise ParseError(path, 0, "routine {} not found".format(site.routine))
    which = "" if site.nth == 1 else " number {}".format(site.nth)
    raise ParseError(path, 0, "{} {}{} not found in {}".format(site.call, site.target, which, site.routine))


def operand_shape(operand, path, lineno):
    """The operand's addressing shape and value: an immediate byte, a direct-page
    or absolute address (indexed by x or y), a long address a label names indexed
    by x (`f:Name,x`), a label, or nothing."""
    if not operand:
        return "implied", None
    long_indexed = re.match(r"^f:([A-Za-z_][A-Za-z0-9_]*),x$", operand)
    if long_indexed is not None:
        return "long,x", long_indexed.group(1)
    immediate = re.match(r"^#" + _RE_HEX + r"$", operand)
    if immediate is not None:
        value = int(immediate.group(1), 16)
        if value > 0xFF:
            raise ParseError(path, lineno, "immediate {} is wider than a byte".format(operand))
        return "imm8", value
    address = re.match(r"^" + _RE_HEX + r"(,[xy])?$", operand)
    if address is not None:
        digits, index = address.group(1), address.group(2) or ""
        if len(digits) == 2 and not index:
            return "dp", int(digits, 16)
        if len(digits) == 4:
            return "abs" + index, int(digits, 16)
        raise ParseError(path, lineno, "operand {} is not a shape this reader assembles"
                         .format(operand))
    if re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", operand):
        return "label", operand
    raise ParseError(path, lineno, "operand {} is not a shape this reader assembles".format(operand))


def assemble(path, instructions, labels, cells=None):
    """The bytes of `instructions`, labels resolved through `labels` (a name to
    its 24-bit address) and the cells a load or store names through `cells` (a
    name to its near address)."""
    cells = cells or {}
    out = bytearray()
    for lineno, _address, mnemonic, operand in instructions:
        shape, value = operand_shape(operand, path, lineno)
        if shape == "label" and mnemonic in _CELL_ACCESSES:
            if value not in cells:
                raise ParseError(path, lineno, "{} names no cell this reader places".format(value))
            shape, value = "abs", cells[value]
        key = (mnemonic, shape)
        if key not in _OPCODES:
            raise ParseError(path, lineno, "'{} {}' is not an instruction this reader assembles "
                             "(grammar not covered — escalate, never guess)".format(mnemonic, operand))
        out.append(_OPCODES[key])
        if shape in ("label", "long,x"):
            if value not in labels:
                raise ParseError(path, lineno, "label {} has no address".format(value))
            target = labels[value]
            out += bytes([target & 0xFF, (target >> 8) & 0xFF])
            if mnemonic == "jsl" or shape == "long,x":
                out.append((target >> 16) & 0xFF)
        elif shape in ("imm8", "dp"):
            out.append(value)
        elif shape.startswith("abs"):
            out += bytes([value & 0xFF, (value >> 8) & 0xFF])
    return bytes(out)


_RE_RAM_ADDR_SIZE = re.compile(r"^ram_addr_size\s+([A-Z]+)$")
_RE_RAM_ORG = re.compile(r"^ram_org\s+" + _RE_HEX + r"$")
_RE_RAM_BYTE = re.compile(r"^ram_byte\s+([A-Za-z_][A-Za-z0-9_]*)$")


def ram_cells(path, lines):
    """The near address of each cell a memory map names, up to its first entry
    this reader does not size: `ram_org` sets the place, and each `ram_byte` names
    the byte there and moves past it. The map must give its cells near addresses
    (`ram_addr_size NEAR`), as the graphics program's does; a cell after the first
    entry not read is placed by nothing, and a window naming it hard-errors."""
    cells = {}
    place = None
    size = None
    for idx, raw in enumerate(lines):
        code = _code_of(raw)
        if not code.startswith("ram_") or code.startswith("ram_verbose"):
            continue
        found = _RE_RAM_ADDR_SIZE.match(code)
        if found is not None:
            size = found.group(1)
            continue
        found = _RE_RAM_ORG.match(code)
        if found is not None:
            place = int(found.group(1), 16)
            continue
        found = _RE_RAM_BYTE.match(code)
        if found is None:
            break
        if place is None or size != "NEAR":
            raise ParseError(path, idx + 1, "{} has no near address: the map sets no place or no near "
                             "address size before it".format(found.group(1)))
        cells[found.group(1)] = place & 0xFFFF
        place += 1
    return cells


def random_number_table_place(source_root, rom):
    """The address of the random number table RandA loads from: where its 256 bytes
    (rng_tbl.dat) lie in the bank the linker loads them into, exactly once."""
    import parse_battle_main_tables
    import parse_monster_sprites

    path = os.path.join(source_root, "src", "field", "rng_tbl.dat")
    with open(path, "rb") as fh:
        table = fh.read()
    bank = parse_monster_sprites.read_segment_bank(source_root, "rng_tbl")
    places = parse_battle_main_tables.places_in_bank(rom, bank, table)
    if len(places) != 1:
        raise ParseError(path, 0, "the random number table's bytes occur {} times in bank ${:02X}, "
                         "expected exactly once".format(len(places), bank >> 16))
    return places[0]


def listing_address(path, lines, label, bank):
    """The address the listing states for `label`: the first local label after it."""
    seen = False
    for idx, raw in enumerate(lines):
        code = _code_of(raw)
        if not code:
            continue
        found = _RE_LABEL.match(code)
        if found is not None:
            if found.group(1) == label:
                seen = True
            continue
        if seen:
            local = _RE_LOCAL.match(code)
            if local is None:
                raise ParseError(path, idx + 1, "{}'s first instruction has no local label"
                                 .format(label))
            return bank | int(local.group(1), 16)
    raise ParseError(path, 0, "label {} not found".format(label))


def leading_calls(path, lines, routine, first_lineno):
    """How many instructions `routine` holds before the line `first_lineno`, each of
    which must be a call (`jsr label`)."""
    count = 0
    inside = False
    for idx, raw in enumerate(lines):
        lineno = idx + 1
        if lineno >= first_lineno:
            break
        code = _code_of(raw)
        if not code:
            continue
        if code.startswith(".proc "):
            inside = code.split()[1] == routine
            continue
        if not inside or code.startswith(".") or _RE_LABEL.match(code):
            continue
        instruction = _RE_INSTRUCTION.match(code)
        if instruction is None or instruction.group(1) != "jsr" or \
                operand_shape((instruction.group(2) or "").strip(), path, lineno)[0] != "label":
            raise ParseError(path, lineno, "{} holds '{}' before its window, where only calls "
                             "are read".format(routine, code))
        count += 1
    if not inside:
        raise ParseError(path, first_lineno, "the window is not inside {}".format(routine))
    return count


def _call_length(site):
    return JSL_LENGTH if site.call == "jsl" else JSR_LENGTH


def place_call_sites(source_root, rom):
    """Each call site's English place, as {asset: Placement} of the call
    instruction, its window proved against the cartridge."""
    import parse_battle_main_tables
    import parse_font_metrics
    import parse_monster_sprites

    if rom is None:
        raise ParseError(os.path.join(source_root, "src"), 0,
                         "the calls' places are read off the cartridge — set FF6_VANILLA_ROM")
    battle_path = os.path.join(source_root, "src", "battle", "battle_main.asm")
    battle_lines = _read_lines(battle_path)
    battle_bank = parse_monster_sprites.read_segment_bank(source_root, "battle_code")
    labels = {name: listing_address(battle_path, battle_lines, name, battle_bank)
              for name in ("Battle_ext", "InitBattle", "UpdateEquip", "UpdateCharProp", "ExecBtlGfx",
                           "InitRAM", "CheckBattleEnd", "_c24903", "MultAB")}
    btlgfx_path = os.path.join(source_root, "src", "btlgfx", "btlgfx_main.asm")
    btlgfx_lines = _read_lines(btlgfx_path)
    btlgfx_bank = parse_monster_sprites.read_segment_bank(source_root, "btlgfx_code")
    labels.update({name: listing_address(btlgfx_path, btlgfx_lines, name, btlgfx_bank)
                   for name in ("_c10286", "_c102b2")})
    labels["RNGTbl"] = random_number_table_place(source_root, rom)
    ram_path = os.path.join(source_root, BTLGFX_RAM_PATH)
    cells = ram_cells(ram_path, _read_lines(ram_path))

    placed = {}
    for site in sorted(CALL_SITES, key=lambda s: s.asset != "EXEC_BATTLE_BATTLE_CALL"):
        path = os.path.join(source_root, site.path)
        lines = _read_lines(path)
        bank = parse_monster_sprites.read_segment_bank(source_root, site.segment)
        span = window(path, lines, site)
        code = assemble(path, span, labels, cells)
        places = parse_battle_main_tables.places_in_bank(rom, bank, code)
        if len(places) != 1:
            raise ParseError(path, span[-1][0], "{}'s {} assembled bytes occur {} times in bank "
                             "${:02X}, expected exactly once"
                             .format(site.asset, len(code), len(places), bank >> 16))
        begin = places[0]
        first_address = span[0][1]
        if first_address is not None and (begin & 0xFFFF) != first_address:
            raise ParseError(path, span[0][0], "{} is at ${:06X}, but its label says ${:04X}"
                             .format(site.asset, begin, first_address))
        length = _call_length(site)
        call_at = begin + len(code) - length
        if site.asset == "EXEC_BATTLE_BATTLE_CALL":
            # ExecBattle's entry: the calls its body makes before the window put it that many
            # calls' bytes earlier.
            labels["ExecBattle"] = begin - leading_calls(path, lines, site.routine, span[0][0]) * JSR_LENGTH
        placed[site.asset] = parse_font_metrics.Placement(language="en", begin=call_at,
                                                          size=length, proved=len(code))
    return placed


def resolver(asset):
    """A parse_rom_regions resolve function for one call site."""

    def resolve(source_root, _rip_rows):
        rom = common.load_vanilla_rom(source_root) if common.find_vanilla_rom(source_root) else None
        return [place_call_sites(source_root, rom)[asset]]

    return resolve

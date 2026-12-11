#!/usr/bin/env python3
"""Unit tests for parse_call_sites.py.

Three layers: the pure helpers (operand shapes, assembly, the listing's
addresses), synthetic call windows exercising the walk and its errors, and the
placement over a cartridge image (skipped cleanly when the disassembly is
absent).

Run: python3 -m unittest tools.asm_parser.test_parse_call_sites
  or: cd tools/asm_parser && python3 -m unittest test_parse_call_sites
"""

from __future__ import annotations

import os
import unittest

import parse_call_sites as pcs
from common import ParseError


def _site(routine="Routine", call="jsr", target="Target", before=2):
    return pcs.CallSite("ASSET", "src/x.asm", routine, call, target, before, "battle_code")


# --- Layer 1: the helpers ------------------------------------------------------

class OperandShapeTests(unittest.TestCase):
    def test_no_operand_is_implied(self):
        self.assertEqual(pcs.operand_shape("", "x.asm", 1), ("implied", None))

    def test_an_immediate_byte(self):
        self.assertEqual(pcs.operand_shape("#$30", "x.asm", 1), ("imm8", 0x30))

    def test_an_immediate_wider_than_a_byte_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            pcs.operand_shape("#$1234", "x.asm", 7)
        self.assertIn("wider than a byte", str(caught.exception))

    def test_direct_page_and_absolute_addresses(self):
        self.assertEqual(pcs.operand_shape("$b2", "x.asm", 1), ("dp", 0xB2))
        self.assertEqual(pcs.operand_shape("$3ed9", "x.asm", 1), ("abs", 0x3ED9))
        self.assertEqual(pcs.operand_shape("$3ed9,x", "x.asm", 1), ("abs,x", 0x3ED9))
        self.assertEqual(pcs.operand_shape("$1850,y", "x.asm", 1), ("abs,y", 0x1850))

    def test_a_label(self):
        self.assertEqual(pcs.operand_shape("UpdateEquip", "x.asm", 1), ("label", "UpdateEquip"))

    def test_shapes_it_does_not_assemble_are_refused(self):
        for operand in ("$123", "($12),y", "$12,x", "f:CharProp+10,x"):
            with self.assertRaises(ParseError, msg=operand):
                pcs.operand_shape(operand, "x.asm", 1)


class AssembleTests(unittest.TestCase):
    LABELS = {"Near": 0xC21234, "Far": 0xC2ABCD}

    def test_each_shape_assembles_to_its_bytes(self):
        code = pcs.assemble("x.asm", [
            (1, None, "php", ""),
            (2, None, "lda", "#$01"),
            (3, None, "lda", "$3ed9,x"),
            (4, None, "sta", "$1850,y"),
            (5, None, "stz", "$b2"),
            (6, None, "trb", "$b0"),
            (7, None, "tsb", "$3ebc"),
            (8, None, "jsr", "Near"),
            (9, None, "jsl", "Far"),
        ], self.LABELS)
        self.assertEqual(code, bytes([0x08, 0xA9, 0x01, 0xBD, 0xD9, 0x3E, 0x99, 0x50, 0x18,
                                      0x64, 0xB2, 0x14, 0xB0, 0x0C, 0xBC, 0x3E,
                                      0x20, 0x34, 0x12, 0x22, 0xCD, 0xAB, 0xC2]))

    def test_an_instruction_it_does_not_assemble_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            pcs.assemble("x.asm", [(9, None, "jmp", "Near")], self.LABELS)
        self.assertIn("escalate, never guess", str(caught.exception))

    def test_a_label_with_no_address_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            pcs.assemble("x.asm", [(9, None, "jsr", "Nowhere")], self.LABELS)
        self.assertIn("label Nowhere has no address", str(caught.exception))

    def test_the_call_lengths(self):
        self.assertEqual(pcs._call_length(_site(call="jsr")), pcs.JSR_LENGTH)
        self.assertEqual(pcs._call_length(_site(call="jsl")), pcs.JSL_LENGTH)


# --- Layer 2: synthetic windows ------------------------------------------------

ROUTINE = """\
; a routine before it
Other:
@0000:  rts

; the routine the window is read in
Routine:
@0010:  php                 ; push the status
        shortai
:       lda     $3ed9,x     ; anonymous label
        .a8
        jsr     Target
        rts
"""


class WindowTests(unittest.TestCase):
    def _lines(self, text):
        return text.splitlines(keepends=True)

    def test_the_window_holds_the_call_and_the_instructions_before_it(self):
        span = pcs.window("x.asm", self._lines(ROUTINE), _site(before=2))
        self.assertEqual([(mnemonic, operand) for _l, _a, mnemonic, operand in span],
                         [("sep", "#$30"), ("lda", "$3ed9,x"), ("jsr", "Target")])

    def test_a_local_label_gives_the_first_instructions_address_and_a_macro_expands(self):
        span = pcs.window("x.asm", self._lines(ROUTINE), _site(before=3))
        self.assertEqual(span[0][1:], (0x0010, "php", ""))
        self.assertEqual(span[1][1:], (None, "sep", "#$30"))

    def test_a_directive_with_a_local_label_gives_its_address_to_the_next_instruction(self):
        lines = ["Entry:\n", "@5d57:  .a8\n", "        php\n", "        jsr     Far\n"]
        site = _site(routine="Entry", call="jsr", target="Far", before=1)
        self.assertEqual(pcs.window("x.asm", lines, site),
                         [(3, 0x5D57, "php", ""), (4, None, "jsr", "Far")])

    def test_too_few_instructions_before_the_call_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            pcs.window("x.asm", self._lines(ROUTINE), _site(before=4))
        self.assertIn("has only 3 instructions before it", str(caught.exception))

    def test_a_missing_routine_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            pcs.window("x.asm", self._lines(ROUTINE), _site(routine="Elsewhere"))
        self.assertIn("routine Elsewhere not found", str(caught.exception))

    def test_a_call_the_routine_does_not_make_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            pcs.window("x.asm", self._lines(ROUTINE), _site(target="Absent"))
        self.assertIn("jsr Absent not found in Routine", str(caught.exception))

    def test_a_line_that_is_no_instruction_is_refused(self):
        text = "Routine:\n        LDA     #$01\n        jsr     Target\n"
        with self.assertRaises(ParseError) as caught:
            pcs.window("x.asm", self._lines(text), _site(before=1))
        self.assertIn("is not an instruction", str(caught.exception))


class ListingAddressTests(unittest.TestCase):
    def test_a_label_is_at_its_first_instructions_local_label(self):
        lines = ROUTINE.splitlines(keepends=True)
        self.assertEqual(pcs.listing_address("x.asm", lines, "Routine", 0xC20000), 0xC20010)

    def test_a_first_instruction_with_no_local_label_is_refused(self):
        lines = "Routine:\n        rts\n".splitlines(keepends=True)
        with self.assertRaises(ParseError) as caught:
            pcs.listing_address("x.asm", lines, "Routine", 0xC20000)
        self.assertIn("has no local label", str(caught.exception))

    def test_a_missing_label_is_refused(self):
        with self.assertRaises(ParseError):
            pcs.listing_address("x.asm", ROUTINE.splitlines(keepends=True), "Absent", 0xC20000)


PROC = """\
.proc ExecBattle
        jsr     First
        jsr     Second
        lda     $b2
        jsl     Battle_ext
.endproc
"""


class LeadingCallsTests(unittest.TestCase):
    def test_the_calls_before_the_window_are_counted(self):
        lines = PROC.splitlines(keepends=True)
        self.assertEqual(pcs.leading_calls("x.asm", lines, "ExecBattle", 4), 2)

    def test_anything_but_a_call_before_the_window_is_refused(self):
        lines = PROC.splitlines(keepends=True)
        with self.assertRaises(ParseError) as caught:
            pcs.leading_calls("x.asm", lines, "ExecBattle", 5)
        self.assertIn("where only calls are read", str(caught.exception))

    def test_a_window_outside_the_routine_is_refused(self):
        lines = PROC.splitlines(keepends=True)
        with self.assertRaises(ParseError) as caught:
            pcs.leading_calls("x.asm", lines, "Elsewhere", 4)
        self.assertIn("not inside Elsewhere", str(caught.exception))


# --- Layer 3: the placement ----------------------------------------------------

def _find_source_root():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.join(here, "..", "..", "original-src")
    if os.path.isfile(os.path.join(root, "src", "battle", "battle_main.asm")):
        return root
    return None


class CallSitesTableTests(unittest.TestCase):
    def test_the_nine_calls_in_the_order_the_stack_holds_their_returns(self):
        self.assertEqual([site.asset for site in pcs.CALL_SITES], [
            "FIELD_MAIN_EXEC_BATTLE_CALL", "EXEC_BATTLE_BATTLE_CALL", "BATTLE_MAIN_INIT_BATTLE_CALL",
            "INIT_CHARS_UPDATE_EQUIP_CALL", "BATTLE_LOOP_UPDATE_CHAR_PROP_CALL",
            "UPDATE_CHAR_PROP_UPDATE_EQUIP_CALL", "BATTLE_LOOP_CHECK_BATTLE_END_CALL",
            "WIN_BATTLE_WRAP_UP_CALL", "LOSE_BATTLE_WRAP_UP_CALL"])

    def test_the_wrap_ups_three_calls_are_placed_by_the_instructions_before_them(self):
        # battle_main.asm:111-113, :15294-15296 and :15590-15592: each window is the call and the two
        # instructions before it.
        sites = {site.asset: site for site in pcs.CALL_SITES}
        for asset, routine, target in (("BATTLE_LOOP_CHECK_BATTLE_END_CALL", "BattleLoop", "CheckBattleEnd"),
                                       ("WIN_BATTLE_WRAP_UP_CALL", "WinBattle", "_c24903"),
                                       ("LOSE_BATTLE_WRAP_UP_CALL", "LoseBattle", "_c24903")):
            site = sites[asset]
            self.assertEqual((site.path, site.routine, site.call, site.target, site.before, site.segment),
                             ("src/battle/battle_main.asm", routine, "jsr", target, 2, "battle_code"), asset)


@unittest.skipUnless(_find_source_root(), "original-src battle_main.asm not present")
class PlacementTests(unittest.TestCase):
    """place_call_sites() over images that do not hold the calls; the places on the
    cartridge itself are asserted by test_parse_rom_regions.py."""

    def test_not_placed_without_a_cartridge(self):
        with self.assertRaises(ParseError) as caught:
            pcs.place_call_sites(_find_source_root(), None)
        self.assertIn("FF6_VANILLA_ROM", str(caught.exception))

    def test_a_window_the_image_does_not_hold_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            pcs.place_call_sites(_find_source_root(), bytearray(0x300000))
        self.assertIn("occur 0 times", str(caught.exception))


if __name__ == "__main__":
    unittest.main()

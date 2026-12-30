#!/usr/bin/env python3
"""Unit tests for parse_level_up.py.

Three layers per the parser-test discipline:
  1. pure helpers (the language-fork reader);
  2. synthetic asm fragments (both branches, malformed forks, length guards);
  3. end-to-end against the real original-src event.asm + const.inc (skipped
     cleanly when the rip/clone is absent).

Python 3 stdlib only (unittest, tempfile). Run:
    python3 -m unittest discover -s tools/asm_parser -p 'test_parse_*.py'
"""

from __future__ import annotations

import os
import shutil
import tempfile
import unittest

import common
import parse_battle_main_tables as pbmt
import parse_level_up as plu
from common import ParseError


def _write_asm(text):
    fd, path = tempfile.mkstemp(suffix=".asm")
    with os.fdopen(fd, "w", encoding="utf-8") as fh:
        fh.write(text)
    return path


# --- Layer 1 + 2: the language fork over synthetic input ---------------------

class LangForkTests(unittest.TestCase):
    GOOD = ("LevelUpMP:\n\n"
            ".if LANG_EN\n"
            "        .byte   4,4,5  ; 2-4\n"
            ".else\n"
            "        .byte   5,6,7  ; 2-4\n"
            ".endif\n")

    def _read(self, text, count=3, label="LevelUpMP"):
        path = _write_asm(text)
        try:
            return plu.read_lang_forked_byte_run(path, open(path).readlines(),
                                                 label, count)
        finally:
            os.unlink(path)

    def test_reads_both_branches(self):
        en, jp = self._read(self.GOOD)
        self.assertEqual(en, [4, 4, 5])
        self.assertEqual(jp, [5, 6, 7])

    def test_branch_length_mismatch_errors(self):
        text = self.GOOD.replace("        .byte   5,6,7  ; 2-4\n",
                                 "        .byte   5,6  ; 2-3\n")
        with self.assertRaises(ParseError):
            self._read(text)

    def test_missing_fork_errors(self):
        with self.assertRaises(ParseError):
            self._read("LevelUpMP:\n        .byte   4,4,5\n")

    def test_unexpected_directive_inside_fork_errors(self):
        text = self.GOOD.replace("        .byte   5,6,7  ; 2-4\n",
                                 "        .word   5,6,7\n")
        with self.assertRaises(ParseError):
            self._read(text)

    def test_wrong_count_errors(self):
        with self.assertRaises(ParseError):
            self._read(self.GOOD, count=4)


# --- Layer 3: end-to-end against the real contract ---------------------------

def _find_source_root():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.join(here, "..", "..", "original-src")
    if os.path.isfile(os.path.join(root, "src", "field", "event.asm")):
        return root
    return None


@unittest.skipUnless(_find_source_root(), "original-src event.asm not present")
class EndToEndTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        root = _find_source_root()
        cls.t = plu.read_tables({
            "source_root": root,
            "event_asm": os.path.join(root, "src", "field", "event.asm"),
            "battle_main_asm": os.path.join(root, "src", "battle",
                                            "battle_main.asm"),
            "const_inc": os.path.join(root, "include", "const.inc"),
        })

    def test_progression_lengths(self):
        for key in ("exp", "hp", "mp_en", "mp_jp"):
            self.assertEqual(len(self.t[key]), plu.LEVEL_ROWS, key)

    def test_exp_ramp_and_outlier(self):
        self.assertEqual(self.t["exp"][0], 4)        # level 2
        self.assertEqual(self.t["exp"][-2], 9603)    # level 98
        self.assertEqual(self.t["exp"][-1], 11111)   # level 99, the outlier

    def test_mp_curves_differ_by_language(self):
        self.assertEqual(self.t["mp_en"][0], 4)
        self.assertEqual(self.t["mp_jp"][0], 5)
        self.assertNotEqual(self.t["mp_en"], self.t["mp_jp"])

    def test_hp_curve(self):
        self.assertEqual(self.t["hp"][0], 11)
        self.assertEqual(self.t["hp"][-1], 88)

    def test_ability_levels_and_names(self):
        self.assertEqual(self.t["bushido"], [1, 6, 12, 15, 24, 34, 44, 70])
        self.assertEqual(self.t["blitz"], [1, 6, 10, 15, 23, 30, 42, 70])
        self.assertEqual(self.t["bushido_names"][0], "DISPATCH")
        self.assertEqual(self.t["bushido_names"][-1], "CLEAVE")
        self.assertEqual(self.t["blitz_names"][0], "PUMMEL")
        self.assertEqual(self.t["blitz_names"][-1], "BUM_RUSH")

    def test_learn_flags_are_cumulative(self):
        self.assertEqual(self.t["learn_flags"],
                         [0x00, 0x01, 0x03, 0x07, 0x0F, 0x1F, 0x3F, 0x7F, 0xFF])

    def test_level_modifiers_are_signed(self):
        self.assertEqual(self.t["level_mod_signed"], [0, 2, 5, -3])
        self.assertEqual(self.t["mod_names"],
                         ["NORMAL", "HIGH", "VERY_HIGH", "LOW"])

    def test_the_curves_level_one_rows_are_the_bytes_before_them(self):
        # A level-up to level 1 reads LevelUpHP-1 and LevelUpMP-1
        # (battle_main.asm:15768-15773): BlitzLevelTbl's last, the level the
        # eighth blitz is learned at (event.asm:1240), and LevelUpHP's last, the
        # HP gained on reaching 99 (:1395).
        self.assertEqual(self.t["hp_level_1"], 70)
        self.assertEqual(self.t["mp_level_1"], 88)

    def test_the_experience_steps_are_196_bytes_little_endian(self):
        steps = plu.read_level_up_exp_bytes(_find_source_root())
        self.assertEqual(len(steps), 196)
        self.assertEqual(list(steps[:4]), [4, 0, 8, 0])         # levels 2, 3
        self.assertEqual(list(steps[-2:]), [0x67, 0x2B])        # 11111, level 99


# --- the bank maps: the curves follow the table before them -------------------

_BANK_MAP = ("memory {{\n"
             "    bank_e6: start = $e60000, size = $10000, type = ro;\n"
             "}}\n\n"
             "segments {{\n"
             "# bank_e6\n"
             "    map_pal_anim: load = bank_e6, type = ro;\n"
             "{}"
             "    init_lore: load = bank_e6, type = ro;\n"
             "}}\n")
_GOOD_SEGMENTS = ("    bushido_blitz_level: load = bank_e6, type = ro;\n"
                  "    level_up_hp: load = bank_e6, type = ro;\n"
                  "    level_up_mp: load = bank_e6, type = ro;\n")


class BankMapTests(unittest.TestCase):
    """assert_curves_follow_their_neighbors() over two synthetic bank maps."""

    def _check(self, segments, jp_segments=None):
        root = tempfile.mkdtemp()
        try:
            os.makedirs(os.path.join(root, "cfg"))
            for name, body in (("ff6-en.cfg", segments),
                               ("ff6-jp.cfg", jp_segments or segments)):
                with open(os.path.join(root, "cfg", name), "w",
                          encoding="utf-8") as fh:
                    fh.write(_BANK_MAP.format(body))
            plu.assert_curves_follow_their_neighbors(root)
        finally:
            shutil.rmtree(root)

    def test_three_consecutive_segments_in_one_area_pass(self):
        self._check(_GOOD_SEGMENTS)

    def test_reads_only_the_segments_block(self):
        entries = None
        root = tempfile.mkdtemp()
        try:
            path = os.path.join(root, "ff6-en.cfg")
            with open(path, "w", encoding="utf-8") as fh:
                fh.write(_BANK_MAP.format(_GOOD_SEGMENTS))
            entries = plu.read_bank_map_segments(path)
        finally:
            shutil.rmtree(root)
        self.assertEqual([name for name, _attributes, _lineno in entries],
                         ["map_pal_anim", "bushido_blitz_level", "level_up_hp",
                          "level_up_mp", "init_lore"])
        self.assertEqual(entries[2][1], {"load": "bank_e6", "type": "ro"})

    def test_a_segment_between_is_refused(self):
        segments = _GOOD_SEGMENTS.replace(
            "    level_up_mp:", "    magic_name: load = bank_e6, type = ro;\n"
                               "    level_up_mp:")
        with self.assertRaises(ParseError) as caught:
            self._check(_GOOD_SEGMENTS, segments)
        self.assertIn("not consecutive", str(caught.exception))

    def test_an_offset_on_a_curve_is_refused(self):
        segments = _GOOD_SEGMENTS.replace(
            "level_up_mp: load = bank_e6, type = ro;",
            "level_up_mp: load = bank_e6, type = ro, offset = $f502;")
        with self.assertRaises(ParseError) as caught:
            self._check(segments)
        self.assertIn("carries offset", str(caught.exception))

    def test_an_align_on_a_curve_is_refused(self):
        segments = _GOOD_SEGMENTS.replace(
            "level_up_hp: load = bank_e6, type = ro;",
            "level_up_hp: load = bank_e6, type = ro, align = $10;")
        with self.assertRaises(ParseError) as caught:
            self._check(segments)
        self.assertIn("carries align", str(caught.exception))

    def test_two_memory_areas_are_refused(self):
        segments = _GOOD_SEGMENTS.replace(
            "level_up_mp: load = bank_e6", "level_up_mp: load = bank_e7")
        with self.assertRaises(ParseError) as caught:
            self._check(segments)
        self.assertIn("2 memory areas", str(caught.exception))


class SegmentEndTests(unittest.TestCase):
    """assert_table_ends_its_segment() over a synthetic source tree."""

    GOOD = (".pushseg\n"
            ".segment \"bushido_blitz_level\"\n\n"
            "; e6/f490\n"
            "BushidoLevelTbl:\n"
            "        .byte   1,6,12\n\n"
            "BlitzLevelTbl:\n"
            "        .byte   1,6,70\n\n"
            ".segment \"natural_magic\"\n")

    def _check(self, *texts):
        root = tempfile.mkdtemp()
        try:
            for which, text in enumerate(texts):
                directory = os.path.join(root, "src", "part{}".format(which))
                os.makedirs(directory)
                with open(os.path.join(directory, "event.asm"), "w",
                          encoding="utf-8") as fh:
                    fh.write(text)
            plu.assert_table_ends_its_segment(root, "bushido_blitz_level",
                                              "BlitzLevelTbl")
        finally:
            shutil.rmtree(root)

    def test_the_table_ending_its_segment_passes(self):
        self._check(self.GOOD)

    def test_a_table_after_it_is_refused(self):
        text = self.GOOD.replace(".segment \"natural_magic\"\n",
                                 "OtherTbl:\n        .byte 9\n"
                                 ".segment \"natural_magic\"\n")
        with self.assertRaises(ParseError) as caught:
            self._check(text)
        self.assertIn("ends with OtherTbl", str(caught.exception))

    def test_a_segment_opened_twice_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            self._check(self.GOOD, self.GOOD)
        self.assertIn("opened in 2 places", str(caught.exception))

    def test_a_local_label_does_not_end_the_table(self):
        text = self.GOOD.replace("        .byte   1,6,70\n",
                                 "        .byte   1,6,70\n@here:\n")
        self._check(text)


@unittest.skipUnless(_find_source_root(), "original-src event.asm not present")
class SourceCurveOrderTests(unittest.TestCase):
    """The real bank maps and source hold the curves where the level-1 rows
    need them."""

    def test_both_bank_maps_place_the_curves_after_their_neighbors(self):
        plu.assert_curves_follow_their_neighbors(_find_source_root())

    def test_blitz_levels_and_the_hp_curve_end_their_segments(self):
        root = _find_source_root()
        plu.assert_table_ends_its_segment(root, "bushido_blitz_level",
                                          "BlitzLevelTbl")
        plu.assert_table_ends_its_segment(root, "level_up_hp", "LevelUpHP")


# --- the run the level check reads at a level of 0 ----------------------------

@unittest.skipUnless(_find_source_root(), "original-src event.asm not present")
class LevelUpExpRunPlacementTests(unittest.TestCase):
    """place_level_up_exp_run() over an image of zeros holding the real
    source's experience steps and CheckLevelUp's long add from two bytes before
    them, each where the case puts it."""

    IMAGE_SIZE = 0x300000
    STEPS_AT = 0xED8220
    OTHER_STEPS_AT = 0xEDA000
    # CheckLevelUp's add (battle/battle_main.asm:15723, c2/607e).
    ADD_AT = 0xC2607E

    @classmethod
    def setUpClass(cls):
        cls.root = _find_source_root()
        cls.steps = plu.read_level_up_exp_bytes(cls.root)

    def _image(self, steps, adds):
        rom = bytearray(self.IMAGE_SIZE)
        for at in steps:
            offset = common.hirom_file_offset(at)
            rom[offset:offset + len(self.steps)] = self.steps
        target = self.STEPS_AT - 2
        add = bytes([pbmt.ADC_LONG_X, target & 0xFF, (target >> 8) & 0xFF,
                     target >> 16])
        for add_at in adds:
            offset = common.hirom_file_offset(add_at)
            rom[offset:offset + len(add)] = add
        return rom

    def test_the_run_is_64_kb(self):
        self.assertEqual(plu.LEVEL_UP_EXP_RUN, 65536)

    def test_placed_once_from_two_bytes_before_the_steps(self):
        placed = plu.place_level_up_exp_run(
            self.root, self._image([self.STEPS_AT], [self.ADD_AT]))
        self.assertEqual([(p.language, p.begin, p.size, p.proved)
                          for p in placed],
                         [("en", self.STEPS_AT - 2, 65536, 196)])

    def test_not_placed_without_a_cartridge(self):
        with self.assertRaises(ParseError) as caught:
            plu.place_level_up_exp_run(self.root, None)
        self.assertIn("FF6_VANILLA_ROM", str(caught.exception))

    def test_the_steps_found_twice_are_refused(self):
        rom = self._image([self.STEPS_AT, self.OTHER_STEPS_AT], [self.ADD_AT])
        with self.assertRaises(ParseError) as caught:
            plu.place_level_up_exp_run(self.root, rom)
        self.assertIn("occur 2 times", str(caught.exception))

    def test_a_missing_long_add_is_refused(self):
        with self.assertRaises(ParseError) as caught:
            plu.place_level_up_exp_run(self.root,
                                       self._image([self.STEPS_AT], []))
        self.assertIn("0 long adds of LevelUpExp-2", str(caught.exception))


@unittest.skipUnless(_find_source_root() and common.find_vanilla_rom(_find_source_root()),
                     "original-src or the vanilla ROM not present")
class CartridgeTests(unittest.TestCase):
    """The run and the level-1 rows on the cartridge itself."""

    @classmethod
    def setUpClass(cls):
        cls.root = _find_source_root()
        cls.rom = common.load_vanilla_rom(cls.root)

    def test_the_run_begins_two_bytes_before_the_steps(self):
        placed = plu.place_level_up_exp_run(self.root, self.rom)
        self.assertEqual([(p.language, p.begin, p.size, p.proved)
                          for p in placed],
                         [("en", 0xED821E, 65536, 196)])

    def test_the_bytes_before_the_curves_are_the_level_one_rows(self):
        tables = plu.read_tables({
            "source_root": self.root,
            "event_asm": os.path.join(self.root, "src", "field", "event.asm"),
            "battle_main_asm": os.path.join(self.root, "src", "battle",
                                            "battle_main.asm"),
            "const_inc": os.path.join(self.root, "include", "const.inc"),
        })
        plu.check_level_one_bytes(self.root, tables, self.rom)
        self.assertEqual(self.rom[common.hirom_file_offset(0xE6F49F)], 70)
        self.assertEqual(self.rom[common.hirom_file_offset(0xE6F501)], 88)

    def test_a_level_one_row_the_cartridge_does_not_hold_is_refused(self):
        tables = plu.read_tables({
            "source_root": self.root,
            "event_asm": os.path.join(self.root, "src", "field", "event.asm"),
            "battle_main_asm": os.path.join(self.root, "src", "battle",
                                            "battle_main.asm"),
            "const_inc": os.path.join(self.root, "include", "const.inc"),
        })
        tables["mp_level_1"] = 87
        with self.assertRaises(ParseError) as caught:
            plu.check_level_one_bytes(self.root, tables, self.rom)
        self.assertIn("the level-1 row 87", str(caught.exception))


if __name__ == "__main__":
    unittest.main()

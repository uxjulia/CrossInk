"""Regression tests for kerning extracted by both bitmap font converters."""

from pathlib import Path
import sys
from types import SimpleNamespace as Record
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "lib/EpdFont/scripts"))

from font_kerning import extract_raw_kerning


def pair_subtable(**adjustments):
    return Record(
        Format=1,
        Coverage=Record(glyphs=["A"]),
        PairSet=[Record(PairValueRecord=[
            Record(SecondGlyph=right, Value1=Record(XAdvance=advance) if advance else None)
            for right, advance in adjustments.items()
        ])],
    )


def class_subtable(advance):
    return Record(
        Format=2,
        Coverage=Record(glyphs=["A"]),
        ClassDef1=None,
        ClassDef2=Record(classDefs={"V": 1, "W": 1, "Y": 1}),
        Class1Record=[Record(Class2Record=[Record(Value1=None), Record(Value1=Record(XAdvance=advance))])],
    )


def lookup(*subtables, kind=2):
    return Record(LookupType=kind, SubTable=subtables)


def font_with(*lookups, legacy=None):
    font = {}
    if lookups:
        features = [Record(FeatureTag="kern", Feature=Record(LookupListIndex=list(range(len(lookups)))))]
        font["GPOS"] = Record(table=Record(
            FeatureList=Record(FeatureRecord=features), LookupList=Record(Lookup=lookups),
        ))
    if legacy is not None:
        font["kern"] = Record(kernTables=[Record(kernTable=legacy)])
    return font


class FontKerningTest(unittest.TestCase):
    glyphs = {"A", "V", "W", "Y"}

    def test_pair_exception_beats_class_including_zero_but_separate_lookup_adds(self):
        font = font_with(
            lookup(pair_subtable(V=-80, W=0), class_subtable(-70)),
            lookup(pair_subtable(V=-10)),
        )
        self.assertEqual(extract_raw_kerning(font, self.glyphs), {("A", "V"): -90, ("A", "Y"): -70})

    def test_class_coverage_blocks_later_matches_even_at_zero(self):
        font = font_with(lookup(class_subtable(0), pair_subtable(V=-80), class_subtable(-70)))
        self.assertEqual(extract_raw_kerning(font, self.glyphs), {})

    def test_gpos_replaces_legacy_for_the_whole_font(self):
        legacy = {("A", "V"): -40, ("A", "W"): -20}
        extension = Record(ExtensionLookupType=2, ExtSubTable=pair_subtable(V=-40))
        font = font_with(lookup(extension, kind=9), legacy=legacy)
        self.assertEqual(extract_raw_kerning(font, self.glyphs), {("A", "V"): -40})
        self.assertEqual(extract_raw_kerning(font, {"A", "W"}), {})

    def test_legacy_used_without_gpos_pair_positioning(self):
        legacy = {("A", "V"): -40, ("A", "Z"): -20}
        non_pair = Record(ExtensionLookupType=8)
        for font in (font_with(legacy=legacy), font_with(lookup(non_pair, kind=9), legacy=legacy)):
            with self.subTest(font=font):
                self.assertEqual(extract_raw_kerning(font, self.glyphs), {("A", "V"): -40})


if __name__ == "__main__":
    unittest.main()

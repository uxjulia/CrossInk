"""Extract horizontal kerning in design units for the bitmap font converters."""


def _x_advance(record):
    return getattr(getattr(record, "Value1", None), "XAdvance", 0) or 0


def _add_pair(kerning, pair, advance):
    if advance:
        kerning[pair] = kerning.get(pair, 0) + advance


def _extract_pair_positioning(subtable, glyphs, kerning, claimed_pairs, claimed_left):
    # The first matching subtable wins, even when it specifies no adjustment.
    if subtable.Format == 1:
        for left, pair_set in zip(subtable.Coverage.glyphs, subtable.PairSet):
            if left not in glyphs or left in claimed_left:
                continue
            for record in pair_set.PairValueRecord:
                pair = (left, record.SecondGlyph)
                if record.SecondGlyph not in glyphs or pair in claimed_pairs:
                    continue
                claimed_pairs.add(pair)
                _add_pair(kerning, pair, _x_advance(record))

    elif subtable.Format == 2:
        class_def1 = subtable.ClassDef1.classDefs if subtable.ClassDef1 else {}
        class_def2 = subtable.ClassDef2.classDefs if subtable.ClassDef2 else {}
        left_by_class = {}
        for left in subtable.Coverage.glyphs:
            if left in glyphs and left not in claimed_left:
                left_by_class.setdefault(class_def1.get(left, 0), []).append(left)
                claimed_left.add(left)

        right_by_class = {}
        for right in glyphs:
            right_by_class.setdefault(class_def2.get(right, 0), []).append(right)

        # Expand only nonzero class pairs, avoiding a full glyph-by-glyph scan.
        for class1, record in enumerate(subtable.Class1Record):
            left_glyphs = left_by_class.get(class1)
            if not left_glyphs:
                continue
            for class2, value in enumerate(record.Class2Record):
                advance = _x_advance(value)
                if not advance:
                    continue
                for left in left_glyphs:
                    for right in right_by_class.get(class2, ()):
                        pair = (left, right)
                        if pair not in claimed_pairs:
                            _add_pair(kerning, pair, advance)


def extract_raw_kerning(font, glyphs):
    """Use GPOS pair positioning when available, otherwise use legacy kern."""
    kerning = {}
    has_pair_positioning = False
    if "GPOS" in font:
        gpos = font["GPOS"].table
        lookup_indices = set()
        if gpos.FeatureList:
            for record in gpos.FeatureList.FeatureRecord:
                if record.FeatureTag == "kern":
                    lookup_indices.update(record.Feature.LookupListIndex)

        for index in sorted(lookup_indices):
            lookup = gpos.LookupList.Lookup[index]
            # Matches reset for each lookup so separate lookups can still add.
            claimed_pairs, claimed_left = set(), set()
            for subtable in lookup.SubTable:
                if lookup.LookupType == 9:
                    if subtable.ExtensionLookupType != 2:
                        continue
                    subtable = subtable.ExtSubTable
                elif lookup.LookupType != 2:
                    continue
                has_pair_positioning = True
                _extract_pair_positioning(subtable, glyphs, kerning, claimed_pairs, claimed_left)

    if "kern" in font and not has_pair_positioning:
        for subtable in font["kern"].kernTables:
            for (left, right), advance in getattr(subtable, "kernTable", {}).items():
                if left in glyphs and right in glyphs:
                    _add_pair(kerning, (left, right), advance)

    return kerning

#!/bin/bash
set -e
cd "$(dirname "$0")"

# One shared power glyph per device size class. Restrict the source face so
# none of the converter's default character ranges are included.
size="${1:-10}"
case "$size" in
  10|15) ;;
  *) echo "Usage: $0 [10|15]" >&2; exit 2 ;;
esac
"${PYTHON:-python3}" fontconvert.py "ui_symbols_$size" "$size" \
  ../builtinFonts/source/NotoSymbols/NotoSansSymbols2-Regular.ttf \
  --no-default-intervals \
  --additional-intervals 0x23FB,0x23FB \
  > "../builtinFonts/ui_symbols_$size.h"

# RGB24 conversion parity

Run from the repository root:

```sh
DIR=$(mktemp -d)
c++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -Ilib/ImageRgb24/src test/image_rgb24/ImageRgb24Parity.cpp \
  lib/ImageRgb24/src/ImageRgb24.cpp -o "$DIR/rgb24-parity"
"$DIR/rgb24-parity"
rm -r "$DIR"
```

Checks the scalar reference, short and odd-width rows, all byte alignments
and guard bytes. A native build does not execute the ESP32-S3 PIE instructions.

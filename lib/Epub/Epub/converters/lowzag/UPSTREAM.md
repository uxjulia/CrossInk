Vendored lowzag 2.2.1 (commit 05fc50bb3f909d439742719b256671f9bfce15d2),
from https://github.com/lowzag/lowzag. Only its callback-based decoder
is included. See LICENSE for its MIT terms.

Local portability change: bias the color table inputs before shifting so
negative signed right shifts are not required. Pixel rounding is unchanged.

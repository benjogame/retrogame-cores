#!/bin/sh
# Play! (PS2): memoria del JIT pedida a retroGame (ver play.py).
set -e
python3 "$(dirname "$0")/play.py" "$1"

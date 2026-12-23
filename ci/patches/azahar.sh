#!/bin/sh
# Azahar (3DS): JIT del procesador y de los shaders con la memoria que entrega retroGame (ver azahar.py).
set -e
python3 "$(dirname "$0")/azahar.py" "$1"

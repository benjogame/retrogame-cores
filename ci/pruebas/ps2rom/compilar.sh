#!/bin/sh
# Se ejecuta dentro de la imagen ps2dev/ps2dev: sh compilar.sh <carpeta de salida>
set -e
cd "$(dirname "$0")"
T=$(mktemp -d)
CC=mips64r5900el-ps2-elf-gcc
$CC -c inicio.S -o $T/inicio.o -G0
$CC -O2 -G0 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -Wall -Wno-builtin-declaration-mismatch -c prueba.c -o $T/prueba.o
dvp-as vu1.vsm -o $T/vu1.o
$CC -nostdlib -nostartfiles -G0 -T rom.ld $T/inicio.o $T/prueba.o $T/vu1.o -o $T/rom.elf -lgcc
mips64r5900el-ps2-elf-objcopy -O binary $T/rom.elf $T/rom.raw 2>/dev/null
mips64r5900el-ps2-elf-objdump -h $T/rom.elf
cp $T/rom.elf $T/rom.raw "$1/"

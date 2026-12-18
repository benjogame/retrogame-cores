#!/bin/sh
# FinalBurn Neo: además de su pantalla de error, que escriba en el registro qué romsets necesita
# (el juego, su padre y la BIOS de placa). retroGame lo usa para explicar el fallo en español.
set -e
F="$1/src/burner/libretro/libretro.cpp"
perl -0pi -e 's/(sprintf\(s2, RETRO_ERROR_MESSAGES_05, rom_name, sp1, parent_name, sp2, bios_name\);)/$1\n\t\t\tHandleMessage(RETRO_LOG_ERROR, "[FBNeo] Romsets needed: %s %s %s\\n", rom_name, parent_name, bios_name);/' "$F"
grep -q "Romsets needed" "$F"

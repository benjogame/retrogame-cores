ENTRY(_start)
SECTIONS {
	.inicio 0xBFC00000 : { *(.inicio) }
	_carga = 0xBFC01000;
	_texto = 0x80100000;
	.text 0x80100000 : AT(0xBFC01000) { *(.text*) *(.vutext*) . = ALIGN(16); *(.rodata*) *(.sdata*) *(.data*) *(.lit4) *(.lit8) . = ALIGN(16); }
	_fin_datos = .;
	.bss 0x80200000 (NOLOAD) : { *(.sbss*) *(.scommon) *(.bss*) *(COMMON) . = ALIGN(16); _fin = .; }
	/DISCARD/ : { *(.reginfo) *(.MIPS*) *(.comment) *(.eh_frame*) *(.pdr) *(.mdebug*) *(.gnu*) }
}

ENTRY(start)
SECTIONS
{
	. = 0x80010000;
	.text : { *(.text.start) *(.text*) *(.rodata*) *(.data*) *(.sdata*) }
	.bss : { *(.sbss*) *(.bss*) *(COMMON) }
	/DISCARD/ : { *(.MIPS.*) *(.comment) *(.reginfo) *(.pdr) *(.gnu.*) *(.note*) }
}

ENTRY(entry)
SECTIONS {
  . = 0xffffffff80200000;
  .text : { *(.start) *(.text*) }
  .rodata : { *(.rodata*) }
  . = ALIGN(4096);
  .data : { *(.data*) }
  . = ALIGN(4096);
  bss_start = .;
  .bss : { *(.bss*) *(COMMON) }
  bss_end = .;
  /DISCARD/ : { *(.eh_frame*) *(.comment*) *(.note*) }
}

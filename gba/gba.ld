/* GBA linker script.
   ROM: code (Thumb) and read-only data, plus the WHD game data blob.
   IWRAM (32K, fast): only sections explicitly tagged .iwram* (hot ARM code, hot tables) and the stacks.
   EWRAM (256K): all ordinary .data/.bss and the heap, so that rp2040-doom's 16-bit "short pointers"
   (4-byte units from 0x02000000) can reach every heap and static object. */
OUTPUT_FORMAT("elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)
MEMORY {
  rom   : ORIGIN = 0x08000000, LENGTH = 32M
  iwram : ORIGIN = 0x03000000, LENGTH = 32K - 0x1000
  ewram : ORIGIN = 0x02000000, LENGTH = 256K
}
SECTIONS {
  .text : {
    KEEP(*(.crt0))
    *(.text .text.* .gnu.linkonce.t.*)
    __text_end = .;
    *(.rodata .rodata.* .gnu.linkonce.r.*)
    . = ALIGN(4);
    __init_array_start = .; KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array)) __init_array_end = .;
    . = ALIGN(4);
  } > rom
  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > rom
  .ARM.exidx : { *(.ARM.exidx* .gnu.linkonce.armexidx.*) } > rom

  .iwram : ALIGN(4) {
    __iwram_start = .;
    *(.iwram .iwram.*)
    *iwram.o(.text .text.* .data .data.*)
    . = ALIGN(4);
    __iwram_end = .;
  } > iwram AT > rom
  __iwram_lma = LOADADDR(.iwram);
  .iwram_bss (NOLOAD) : ALIGN(4) { __bss_start = .; *(.iwram_bss .iwram_bss.*) . = ALIGN(4); __bss_end = .; } > iwram

  .ewram : ALIGN(4) {
    __ewram_start = .;
    *(.ewram .ewram.*)
    *(.data .data.* .gnu.linkonce.d.*)
    . = ALIGN(4);
    __ewram_end = .;
  } > ewram AT > rom
  __ewram_lma = LOADADDR(.ewram);
  .sbss (NOLOAD) : ALIGN(4) {
    __sbss_start = .;
    *(.sbss .sbss.* .bss .bss.* .gnu.linkonce.b.* COMMON)
    . = ALIGN(4);
    __sbss_end = .;
    __heap_start = .;
    end = .; __end__ = .;
  } > ewram
  __heap_end = ORIGIN(ewram) + LENGTH(ewram);
  /DISCARD/ : { *(.comment) *(.ARM.attributes) }
}

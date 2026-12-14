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
  /* OBJ tile VRAM after the COLORMAP copy (34 * 256 bytes at 0x06014000), unused in Mode 4.
     16/32-bit accesses only (no byte writes); 16-bit reads cost 1 cycle, 32-bit 2. */
  vram  : ORIGIN = 0x06016200, LENGTH = 0x1E00
  /* the 2.5 KB left unused after each 38,400-byte Mode 4 page */
  vgap0 : ORIGIN = 0x06009600, LENGTH = 0xA00
  vgap1 : ORIGIN = 0x06013600, LENGTH = 0xA00
}
SECTIONS {
  .text : {
    KEEP(*(.crt0))
    *(.text .text.* .gnu.linkonce.t.*)
    __text_end = .;
    KEEP(*(.rodata.save_type))
    *(EXCLUDE_FILE(*gba_whd.o) .rodata EXCLUDE_FILE(*gba_whd.o) .rodata.* .gnu.linkonce.r.*)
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
  .iwram_bss (NOLOAD) : ALIGN(4) {
    __bss_start = .;
    *(.iwram_bss .iwram_bss.*)
    /* Hot renderer state (EWRAM costs 6 cycles per word, IWRAM 1) */
    *(.bss.dc_* .bss.ds_* .bss.dscount .bss.dccount .bss.viewx .bss.viewy .bss.viewz .bss.viewangle .bss.viewcos .bss.viewsin .bss.viewplayer .bss.viewwidth .bss.viewheight .bss.viewwindowx .bss.viewwindowy .bss.centerx .bss.centery .bss.centerxfrac .bss.centeryfrac .bss.projection .bss.detailshift .bss.extralight .bss.fixedcolormap .bss.validcount .bss.framecount .bss.clipangle .bss.colfunc .bss.spanfunc .bss.basecolfunc .bss.fuzzcolfunc .bss.transcolfunc .bss.fuzzpos .bss.basexscale .bss.baseyscale .bss.planeheight .bss.planezlight .bss.floorplane .bss.ceilingplane .bss.lastvisplane .bss.lastopening .bss.flat_cached.* .bss.rw_* .bss.worldtop .bss.worldbottom .bss.worldhigh .bss.worldlow .bss.pixhigh .bss.pixlow .bss.pixhighstep .bss.pixlowstep .bss.topfrac .bss.topstep .bss.bottomfrac .bss.bottomstep .bss.toptexture .bss.bottomtexture .bss.midtexture .bss.maskedtexture .bss.maskedtexturecol .bss.markfloor .bss.markceiling .bss.segtextured .bss.walllights .bss.curline .bss.frontsector .bss.backsector .bss.sidedef .bss.linedef .bss.ds_p .bss.newend .bss.sprtopscreen .bss.spryscale .bss.mfloorclip .bss.mceilingclip .bss.spritelights .bss.vissprite_p .bss.pspritescale .bss.pspriteiscale .bss.colormaps .bss.textureheight .bss.gba_flat_table .bss.gba_tex_table .bss.gba_sprite_table .bss.gba_lump_table)
    . = ALIGN(4);
    __bss_end = .;
  } > iwram

  /* renderer arrays read every column or span; never written a byte at a time. Zeroed by main(). */
  .vram_bss (NOLOAD) : ALIGN(4) {
    __vram_bss_start = .;
    *(.bss.gba_flat_cache .bss.floorclip .bss.ceilingclip .bss.spanstart .bss.yslope)
    . = ALIGN(4);
    __vram_bss_end = .;
  } > vram
  .vgap0_bss (NOLOAD) : ALIGN(4) {
    __vgap0_bss_start = .;
    *(.bss.xtoviewangle .bss.gba_row_ofs)
    . = ALIGN(4);
    __vgap0_bss_end = .;
  } > vgap0
  .vgap1_bss (NOLOAD) : ALIGN(4) {
    __vgap1_bss_start = .;
    *(.bss.cachedheight .bss.cacheddistance .bss.cachedxstep .bss.cachedystep)
    . = ALIGN(4);
    __vgap1_bss_end = .;
  } > vgap1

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

  /* The game data blobs go last, after the load images of .iwram and .ewram, so that everything
     crt0 copies at boot sits at the start of the ROM, well inside the first 16 MB. */
  .gamedata : ALIGN(4) {
    KEEP(*gba_whd.o(.rodata .rodata.*))
    . = ALIGN(4);
  } > rom

  /DISCARD/ : { *(.comment) *(.ARM.attributes) }
}

/* kernel/sysdepend/aarch64/Kernel.ld — load 0x40200000（RAM の先頭 2MiB は QEMU がデバイスツリーを置くので空ける） */

OUTPUT_ARCH(aarch64)

ENTRY(_start)

MEMORY {
    RAM (rwx) : ORIGIN = 0x40200000, LENGTH = 512M
}

SECTIONS {
    . = ORIGIN(RAM);
    .text.boot : { *(.text.boot) } > RAM

    .text : {
        *(.text.vectors)
        *(.text*)
    } > RAM

    .rodata : { *(.rodata*) } > RAM

    .data : { __data_start = .; *(.data*) } > RAM

    /* ユーザープログラム（M9〜M11）: コード 1 ページ + データ・スタック 1 ページを連続で */
    .user : ALIGN(4096) {
        __user_start = .;
        KEEP(*(.user.text))
        . = __user_start + 0x1000;
        KEEP(*(.user.data))
        . = __user_start + 0x2000;
        __user_end = .;
    } > RAM

    .bss (NOLOAD) : {
        __bss_start = .;
        *(EXCLUDE_FILE(*usb/xhci.o) .bss*)
        *(EXCLUDE_FILE(*usb/xhci.o) COMMON)
        /* USB の装置が直接読み書きするメモリ（xhci.c の BSS）は、2MiB の区切りにまとめる。
         * 実機（A733）ではこの 2MiB をキャッシュしないで写す（mmu_a64.c） */
        . = ALIGN(0x200000);
        __usb_nc_start = .;
        *usb/xhci.o(.bss* COMMON)
        . = ALIGN(4096);
        *(.usb_nc*)
        __usb_nc_used = .;
        . = ALIGN(0x200000);
        __usb_nc_end = .;
        __bss_end = .;
    } > RAM
    ASSERT(__usb_nc_end - __usb_nc_start <= 0x200000, "USB DMA area is larger than 2MiB")

    .mmu_bss (NOLOAD) : ALIGN(4096) {
        __mmu_tables_start = .;
        *(.mmu_bss)
        . = ALIGN(4096);
        __mmu_tables_end = .;
    } > RAM

    .stack (NOLOAD) : ALIGN(16) {
        knl_kernel_stack_bottom = .;
        . += 0x10000;
        knl_kernel_stack_top = .;
    } > RAM

    /* ユーザーのページの置き場（uspace.c）。実機（A733）は -Wl,--defsym=__pagepool_min=0x49000000 で、
     * BL31 の領域（0x4800_0000〜0x4900_0000）の後ろへ置く。ここは Image に入らず、0 埋めもしない（確保のとき埋める） */
    PROVIDE(__pagepool_min = 0);
    .pagepool MAX(ALIGN(4096), __pagepool_min) (NOLOAD) : {
        *(.pagepool)
    } > RAM

    /* Image の見出し（reset.S）が使う: 読み込み先から終わり（BSS・スタックまで）までの大きさ */
    __image_size = ADDR(.stack) + SIZEOF(.stack) - ORIGIN(RAM);
}

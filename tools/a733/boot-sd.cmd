# Orange Pi 4 Pro: Tamazusa の SD カード用（SD の FAT 区画の一番上の階層）
echo "Tamazusa: booting from SD"
# Same order as the boot.cmd of the vendor Debian: load, fdt addr, fdt resize, bootm kernel ramdisk fdt
# Memory: kernel 0x40200000 (small), pages 0x49000000 and up, 0x48000000 is the firmware (BL31), disk image 0x60000000
setenv kernel_addr_r 0x42000000
setenv fdt_addr_r 0x45000000
setenv ramdisk_addr_r 0x60000000
# use the DTB and the disk image where they are loaded
setenv fdt_high 0xffffffff
setenv initrd_high 0xffffffff
setenv tmzrd -
if load ${devtype} ${devnum}:${distro_bootpart} ${ramdisk_addr_r} ${prefix}disk.uimg; then
    setenv tmzrd ${ramdisk_addr_r}
fi
if load ${devtype} ${devnum}:${distro_bootpart} ${kernel_addr_r} ${prefix}tamazusa.uimg; then
    if load ${devtype} ${devnum}:${distro_bootpart} ${fdt_addr_r} ${prefix}a733.dtb; then
        fdt addr ${fdt_addr_r}
        fdt resize 65536
        # record on the SD card how far the script came
        env export -t 0x4e000000
        fatwrite ${devtype} ${devnum}:${distro_bootpart} 0x4e000000 tmz-1.txt ${filesize}
        bootm ${kernel_addr_r} ${tmzrd} ${fdt_addr_r}
        fatwrite ${devtype} ${devnum}:${distro_bootpart} 0x4e000000 tmz-2.txt 4
    fi
fi
echo "Tamazusa: boot failed"

# Build dtb.img with mkdtboimg table header and strip trailing page-size padding
# so VNDRBOOT.dtb_size matches dt_table_header.total_size (required by MT6789 LK2 ufdt_apply_overlay)
MKDTBOIMG := $(HOST_OUT_EXECUTABLES)/mkdtboimg$(HOST_EXECUTABLE_SUFFIX)

$(DTB_OUT):
	mkdir -p $(DTB_OUT)

$(INSTALLED_DTBIMAGE_TARGET): $(DTC) $(DTB_OUT) $(MKDTBOIMG)
	@echo "Building unpadded MTK dtb.img"
	$(hide) find $(DTB_OUT)/arch/$(KERNEL_ARCH)/boot/dts -type f -name "*.dtb" | xargs rm -f
	$(call make-kernel-config,$(DTB_OUT),$(ALL_KERNEL_DEFCONFIG_SRCS))
	$(call make-dtb-target,$(TARGET_KERNEL_DTB))
	$(MKDTBOIMG) cfg_create $@ $(BOARD_DTB_CFG) -d $(DTB_OUT)/arch/$(KERNEL_ARCH)/boot/dts
	$(hide) python3 -c "import struct; p='$@'; d=open(p,'rb').read(); ts=struct.unpack_from('>I',d,4)[0]; assert ts<=len(d) and ts>64; open(p,'wb').write(d[:ts])"
	$(hide) touch -c $(DTB_OUT)

# LineageOS 24.0 for UNIWA Q100

[![License: MITNC-1.1](https://img.shields.io/badge/License-MITNC--1.1-red.svg)](LICENSE)

Device tree, Linux 5.10 kernel overlay, and AOSP/LineageOS source patches for **UNIWA Q100** (MediaTek MT6789 / Helio G99, 720x672 BOE `nv3051f` square display, `aw9523b-key` physical QWERTY keyboard, `hyn2_ts_pad` capacitive keypad touchpad, dual `AW88397` SmartPA, rear `imx298` 16MP + front `gc08a8` 8MP cameras, `ST21NFC`, TrustKernel TEE) running **LineageOS 24.0 (Android 17)**.

Built on top of upstream `device/xelex/mt6789-common` (unmodified) and `kernel/xelex/mt6789` (5.10.198) with a self-contained Q100 kernel overlay.

## Highlights

- **Upstream-aligned architecture**: Inherits cleanly from unmodified `device/xelex/mt6789-common`, keeping all Q100 hardware delta isolated in `device/uniwa/Q100` and `kernel_overlay/`.
- **Full OSS 5.10.198 kernel support**: Custom Q100 device tree (`q100.dts`) with stock Q100 `&mtk_gauge` battery fuel-gauge profile (`3450 mAh`, `R_FG_VALUE=5`, 4.435V OCV tables), clean offline charging (KPOC) screen off and power-button wake/boot, full dual-role USB (`scv89602` OTG VBUS `usb-otg-vbus` regulator match & IRQ loop fix, `sc2150` Type-C PD, `extcon-mtk-usb` boot-time role sync), and kernel drivers/fixes for BOE `nv3051f` (`720x672`), `wl28661d` camera LDO, `aw9523b` QWERTY keypad, `hynitron` main touch + keypad touchpad, dual `aw883xx` SmartPA, `sgm3140` flashlight, `st21nfc`, `tkcore` TrustKernel TEE, rear `imx298` + front `gc08a8` camera sensors, and stock-ABI-aligned `mtk-vcodec` hardware video encoding.
- **Native 720x672 + 9:16 Quick Settings mode (`Q100ScreenMode`)**: Treats `720x672` (`0` deg) as portrait without forced letterboxing while keeping 9:16 (`720x1280`) orientation handling intact, plus `display_settings.xml` (`ignoreOrientationRequest="true"`).
- **7-step Display Size slider & Q100 Home Grid profiles**: Tuned `180`–`240 dpi` Display Size steps (`190 dpi` default) and Trebuchet home grids (`5x3`, `5x4` default, `5x5`, `6x3`, `6x4`, `6x5`, `6x6`).
- **OS-level capacitive keypad touch modes (`hyn2_ts_pad`)**: IME-agnostic **Scroll (tap-blocked) / DPAD / Off** modes, configurable physical-key cooldown, typing behavior control, **Keypad touch** Quick Settings tile, and **System Navigation "Off"** mode with full bottom-inset reclaim for physical-key use.
- **Rear & front cameras + hardware H.264 video recording**: `imx298` (rear) and `gc08a8` (front) live preview, capture, switching, 0-degree orientation alignment, Q100 `2.33:1` Y-axis split Aperture camera UI (top 70% viewfinder, bottom 30% controls with monochrome vector mode icons), and `mtk-vcodec` hardware video recording verified on device.
- **Telephony, NFC, Wi-Fi, Bluetooth**: Dual-SIM LTE, calls/SMS, IMS/VoLTE, and `ST21NFC` supported; unused notification/battery LED settings hidden (`config_deviceLightCapabilities=0`, `config_intrusiveNotificationLed=false`).

## Repository Structure

- `device/uniwa/Q100/`: Device configuration, `vendor.prop`, `manifest.xml`, `proprietary-files.txt`, `extract-files.py`, `init.Q100.rc`, `init.recovery.Q100.rc`, physical keyboard `.kl`/`.kcm`/`.idc` + `Q100KeyboardLayout`, `configs/display/display_settings.xml`, `Q100ScreenMode` (9:16 & Keypad Touch tiles), RRO overlays (`CarrierConfigOverlay`, `FrameworksResOverlay`, `LineageSDKOverlay`, `SystemUIOverlay`), and vendor SEPolicy.
- `kernel_overlay/`: Self-contained kernel overlay and `apply_kernel_overlay.sh` for `kernel/xelex/mt6789`.
- `patches/`: 8 clean `git diff` patches (`01`–`08`) for `lineage-24.0` (`patches/README.md`).
- `apply_patches.sh`: Applies all 8 patches idempotently to a `lineage-24.0` tree.
- `tools/copy-partitions/update-binary`: Recovery A->B firmware slot mirror script (`copy-partitions-Q100`).

## Important Notes

- **Slot B Empty Factory Firmware (`copy-partitions` required before first A/B OTA sideload)**: Factory Q100 units ship with Slot B low-level firmware (`lk_b`, `tee_b`, `scp_b`, `sspm_b`, `dpm_b`, `mcupm_b`, `gz_b`, `spmfw_b`, `md1img_b`, etc.) zero-filled (`slot-successful:b: no`). Before sideloading an A/B OTA zip for the first time, run `copy-partitions-Q100-signed.zip` from Slot A Lineage Recovery, then reboot to recovery before sideloading LineageOS.
- **Build Variant (`userdebug` + `release-keys`)**: Follows standard LineageOS release convention (`lineage_Q100-cp2a-userdebug` signed with `release-keys`, with early/insecure ADB overrides removed). Building as `user` causes Lineage Recovery to enforce SELinux (`permissive recovery;` is `userdebug_or_eng` only) and block unsigned third-party sideload zips such as GApps.
- **TEE Identity**: Preserves the stock TrustKernel license properties (`ro.vendor.q1.brd=reeder`, `ro.vendor.q1.mdl=S19 Max Pro S Zoom`) so TrustKernel KeyMint works without modifying TEE firmware.

## Flashing Prebuilt Releases

> **Warning:**
> - Unlock your bootloader first (`fastboot flashing unlock`; wipes userdata).
> - **Do NOT relock the bootloader** after flashing.
> - **NEVER erase or overwrite** low-level/unique partitions (`preloader_raw`, `lk`, `tee`, `scp`, `sspm`, `dpm`, `mcupm`, `gz`, `spmfw`, `md1img`, `seccfg`, `nvram`, `nvdata`, `nvcfg`, `persist`, `proinfo`, `protect1`, `protect2`, `frp`, `para`).

1. Verify checksums:
   ```bash
   sha256sum -c SHA256SUMS.txt
   ```
2. Flash initial boot/recovery partitions to active Slot A in bootloader (`fastboot`) mode and reboot to recovery:
   ```bash
   fastboot flash boot boot.img
   fastboot flash vendor_boot vendor_boot.img
   fastboot flash dtbo dtbo.img
   fastboot flash vbmeta vbmeta.img
   fastboot flash vbmeta_system_a vbmeta_system.img
   fastboot flash vbmeta_vendor_a vbmeta_vendor.img
   fastboot reboot recovery
   ```
3. *(First-time A/B setup)* In Lineage Recovery on Slot A, select **Apply update -> Apply from ADB** and sideload `copy-partitions-Q100-signed.zip`:
   ```bash
   adb sideload copy-partitions-Q100-signed.zip
   ```
   After completion (`status 0`), select **Advanced -> Reboot to recovery**.
4. Select **Factory reset -> Format data/factory reset**, then **Apply update -> Apply from ADB** and sideload the signed LineageOS 24.0 OTA zip:
   ```bash
   adb sideload lineage-24.0-*-UNOFFICIAL-Q100-signed.zip
   ```
5. *(Optional GApps)* Reboot to recovery (**Yes** on prompt or **Advanced -> Reboot to recovery**) so the newly flashed slot becomes active, then sideload your Android 17 ARM64 GApps package (e.g., `NikGapps-core-arm64-17`) and reboot to system.

## Building from Source

1. Initialize and sync the `lineage-24.0` manifest along with:
   - `device/xelex/mt6789-common`
   - `kernel/xelex/mt6789`
   - `hardware/mediatek`
   - `device/mediatek/sepolicy_vndr`
2. Place `device/uniwa/Q100` into `<lineage_root>/device/uniwa/Q100`.
3. Apply the kernel overlay and framework patches:
   ```bash
   ./kernel_overlay/apply_kernel_overlay.sh <lineage_root>/kernel/xelex/mt6789
   ./apply_patches.sh <lineage_root>
   ```
4. Extract proprietary vendor blobs using `device/uniwa/Q100/extract-files.py`.
5. Build and sign with your own release keys:
   ```bash
   source build/envsetup.sh
   lunch lineage_Q100-cp2a-userdebug
   m target-files-package otatools
   ```
   Then run `sign_target_files_apks` and `ota_from_target_files` with your signing keys.

## Support

If this project is helpful, you can support it via [PayPal](https://www.paypal.com/cgi-bin/webscr?cmd=_s-xclick&hosted_button_id=WFXTNDJ3LYB2U).

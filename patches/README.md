# UNIWA Q100 LineageOS 24.0 Patch Set

All patches target the `lineage-24.0` (Android 17, `CP2A`) source tree and can be applied idempotently using `../apply_patches.sh <lineage_root>`.

| # | Target Repository | Patch File | Summary |
| --- | --- | --- | --- |
| 01 | `frameworks/base` | `01_frameworks-base_q100.patch` | Native `720x672` + 9:16 (`720x1280`) dual-mode orientation handling, native full-screen panel fill (no forced letterboxing), 7-step Display Size slider (`180`–`240 dpi`, default `190`), System Navigation "Off" mode (`q100_hide_navbar`), `hyn2_ts_pad` tap-blocking & settings/IME bridge, hardware Home/Side key actions, `SYM` IME picker suppression, keypad backlight timeout, outdoor HBM toggle (`q100_hbm_outdoor_enabled`), lock screen falsing threshold tuning, restricted microG signature spoofing |
| 02 | `frameworks/native` | `02_frameworks-native_q100.patch` | `InputReader` capacitive keypad touch modes (Scroll / DPAD / Off), physical key activity cooldown suppression, rotation-aware DPAD navigation, and `hyn2_ts_pad` pointer flagging (`HYN_KEYPAD_PAD` registered in `MotionEventFlag.aidl`, Rust `MotionFlags`, and C++ `MotionFlag`) |
| 03 | `frameworks/av` | `03_frameworks-av_q100.patch` | Camera HAL sensor orientation override (`0` deg) for rear (`imx298`) and front (`gc08a8`) horizontally mounted sensors |
| 04 | `packages/apps/Settings` | `04_packages-apps-Settings_q100.patch` | Add System Navigation "Off" (`q100_hide_navbar`) option in Gestures -> System navigation |
| 05 | `packages/apps/LineageParts` | `05_packages-apps-LineageParts_q100.patch` | Keypad Touch settings UI (mode, IME behavior, cooldown) and hardware Home/Side key customization under Buttons, plus LiveDisplay outdoor HBM toggle |
| 06 | `lineage-sdk` | `06_lineage-sdk_q100.patch` | Hardware key action constants and settings provider entries for Q100 physical keys |
| 07 | `packages/apps/Launcher3` | `07_packages-apps-Launcher3_q100.patch` | Disable vertical hotseat transposition on the near-square screen, dual-mode (`720x672` / `720x1280`) `WindowBounds.isLandscape()`, and Q100 home grid profiles (`5x3`, `5x4` default, `5x5`, `6x3`, `6x4`, `6x5`, `6x6`) with Q100 DPI display options and database registration |
| 08 | `packages/apps/Aperture` | `08_packages-apps-Aperture_q100.patch` | `2.33:1` Y-axis split camera layout (top 70% preview, bottom 30% controls) with monochrome vector mode icons (Photo, Video, QR) and inset alignment |

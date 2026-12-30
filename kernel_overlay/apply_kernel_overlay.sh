#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
#
# Idempotently applies the UNIWA Q100 kernel overlay onto
# LineageOS/android_kernel_xelex_mt6789 (5.10.198).
#
# Usage:
#   ./apply_kernel_overlay.sh /path/to/kernel/xelex/mt6789

set -euo pipefail

if [ $# -lt 1 ]; then
    echo "Usage: $0 <kernel_source_dir>" >&2
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
KDIR="$(cd "$1" && pwd)"

if [ ! -f "$KDIR/Makefile" ] || [ ! -d "$KDIR/arch/arm64/boot/dts/mediatek" ]; then
    echo "ERROR: $KDIR does not look like an MT6789 kernel source tree" >&2
    exit 1
fi

echo "[Q100] Copying overlay source files into $KDIR ..."
cp -a "$SCRIPT_DIR/arch/." "$KDIR/arch/"
cp -a "$SCRIPT_DIR/drivers/." "$KDIR/drivers/"
cp -a "$SCRIPT_DIR/sound/." "$KDIR/sound/"

append_if_missing() {
    local file="$1"
    local marker="$2"
    local block="$3"
    if ! grep -qF "$marker" "$file"; then
        printf '\n%s\n' "$block" >> "$file"
        echo "  [+] Updated $file ($marker)"
    else
        echo "  [=] Already present in $file ($marker)"
    fi
}

insert_before_endif() {
    local file="$1"
    local marker="$2"
    local block="$3"
    if grep -qF "$marker" "$file"; then
        echo "  [=] Already present in $file ($marker)"
        return
    fi
    python3 - "$file" "$block" <<'PYEOF'
import sys
path, block = sys.argv[1], sys.argv[2]
with open(path, 'r', encoding='utf-8') as f:
    txt = f.read()
idx = txt.rfind('endif')
if idx == -1:
    txt = txt.rstrip() + '\n\n' + block + '\n'
else:
    txt = txt[:idx] + '\n' + block + '\n\n' + txt[idx:]
with open(path, 'w', encoding='utf-8', newline='\n') as f:
    f.write(txt)
PYEOF
    echo "  [+] Updated $file ($marker)"
}

# 1. BOE NV3051F 720x672 DSI panel
insert_before_endif "$KDIR/drivers/gpu/drm/panel/Kconfig" \
    "DRM_PANEL_NV3051F_HD672_DSI_VDO_BOE" \
'config DRM_PANEL_NV3051F_HD672_DSI_VDO_BOE
	tristate "BOE NV3051F 720x672 DSI video mode panel (UNIWA Q100)"
	depends on OF && DRM_MIPI_DSI && BACKLIGHT_CLASS_DEVICE
	help
	  Say Y or M here for the BOE NV3051F 720x672 DSI video panel used
	  on UNIWA Q100.'

append_if_missing "$KDIR/drivers/gpu/drm/panel/Makefile" \
    "CONFIG_DRM_PANEL_NV3051F_HD672_DSI_VDO_BOE" \
    'obj-$(CONFIG_DRM_PANEL_NV3051F_HD672_DSI_VDO_BOE) += panel-nv3051f-hd672-dsi-vdo-boe.o'

# 2. WL28661D 4-channel LDO regulator
insert_before_endif "$KDIR/drivers/regulator/Kconfig" \
    "REGULATOR_WL28661D" \
'config REGULATOR_WL28661D
	tristate "Willsemi WL28661D 4-channel LDO regulator"
	depends on I2C && OF
	select REGMAP_I2C
	help
	  Say Y or M here for the Willsemi WL28661D 4-channel LDO regulator.'

append_if_missing "$KDIR/drivers/regulator/Makefile" \
    "CONFIG_REGULATOR_WL28661D" \
    'obj-$(CONFIG_REGULATOR_WL28661D) += wl28661d-regulator.o'

# 3. AW9523B QWERTY keypad
insert_before_endif "$KDIR/drivers/input/keyboard/Kconfig" \
    "drivers/input/keyboard/aw9523b/Kconfig" \
    'source "drivers/input/keyboard/aw9523b/Kconfig"'

append_if_missing "$KDIR/drivers/input/keyboard/Makefile" \
    "CONFIG_KEYBOARD_AW9523B" \
    'obj-$(CONFIG_KEYBOARD_AW9523B) += aw9523b/'

# 4. Hynitron CST66xx / CST76xx touchscreen & keypad touchpad
insert_before_endif "$KDIR/drivers/input/touchscreen/Kconfig" \
    "drivers/input/touchscreen/hynitron/Kconfig" \
    'source "drivers/input/touchscreen/hynitron/Kconfig"'

append_if_missing "$KDIR/drivers/input/touchscreen/Makefile" \
    "CONFIG_TOUCHSCREEN_HYNITRON_Q100" \
    'obj-$(CONFIG_TOUCHSCREEN_HYNITRON_Q100) += hynitron/'

# 5. Southchip SCV89602D charger
insert_before_endif "$KDIR/drivers/power/supply/Kconfig" \
    "CHARGER_SCV89602" \
'config CHARGER_SCV89602
	tristate "Southchip SCV89602D Switch-Mode Battery Charger"
	depends on I2C && OF && MTK_CHARGER
	help
	  Say Y or M here for the Southchip SCV89602D battery charger IC.'

append_if_missing "$KDIR/drivers/power/supply/Makefile" \
    "CONFIG_CHARGER_SCV89602" \
    'obj-$(CONFIG_CHARGER_SCV89602) += scv89602_charger.o'

# 6. Southchip SC2150 Type-C TCPC
append_if_missing "$KDIR/drivers/misc/mediatek/typec/tcpc/Kconfig" \
    "TCPC_SC2150" \
'config TCPC_SC2150
	tristate "Southchip SC2150 Type-C Port Controller"
	depends on TCPC_CLASS && I2C
	help
	  Say Y or M here for the Southchip SC2150 USB Type-C PD controller.'

append_if_missing "$KDIR/drivers/misc/mediatek/typec/tcpc/Makefile" \
    "CONFIG_TCPC_SC2150" \
    'obj-$(CONFIG_TCPC_SC2150) += tcpc_sc2150.o'

# 7. SGM3140 GPIO Flashlight driver
insert_before_endif "$KDIR/drivers/misc/mediatek/flashlight/Kconfig" \
    "MTK_FLASHLIGHT_SGM3140" \
'config MTK_FLASHLIGHT_SGM3140
	tristate "SGM3140 GPIO Flashlight driver (UNIWA Q100)"
	depends on MTK_FLASHLIGHT && OF
	help
	  Say Y or M here for the SGM3140 GPIO flashlight driver on UNIWA Q100.'

append_if_missing "$KDIR/drivers/misc/mediatek/flashlight/Makefile" \
    "CONFIG_MTK_FLASHLIGHT_SGM3140" \
    'obj-$(CONFIG_MTK_FLASHLIGHT_SGM3140) += flashlights-sgm3140.o'

echo "[Q100] Kernel overlay applied successfully."

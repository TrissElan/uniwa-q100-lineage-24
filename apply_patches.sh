#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PATCH_DIR="${SCRIPT_DIR}/patches"
LINEAGE_ROOT="${1:-$(pwd)}"

if [ ! -d "${LINEAGE_ROOT}" ]; then
  echo "[ERROR] LineageOS root directory does not exist: ${LINEAGE_ROOT}" >&2
  exit 1
fi

PATCH_ENTRIES=(
  "frameworks/base|01_frameworks-base_q100.patch"
  "frameworks/native|02_frameworks-native_q100.patch"
  "frameworks/av|03_frameworks-av_q100.patch"
  "packages/apps/Settings|04_packages-apps-Settings_q100.patch"
  "packages/apps/LineageParts|05_packages-apps-LineageParts_q100.patch"
  "lineage-sdk|06_lineage-sdk_q100.patch"
  "packages/apps/Launcher3|07_packages-apps-Launcher3_q100.patch"
  "packages/apps/Aperture|08_packages-apps-Aperture_q100.patch"
)

for entry in "${PATCH_ENTRIES[@]}"; do
  repo_rel="${entry%%|*}"
  patch_file="${PATCH_DIR}/${entry##*|}"
  repo_dir="${LINEAGE_ROOT}/${repo_rel}"
  if [ ! -f "${patch_file}" ]; then
    echo "[ERROR] Missing patch file: ${patch_file}" >&2
    exit 1
  fi
  if [ ! -d "${repo_dir}" ]; then
    echo "[ERROR] Missing target repository: ${repo_dir}" >&2
    exit 1
  fi
done

applied=0
skipped=0

for entry in "${PATCH_ENTRIES[@]}"; do
  repo_rel="${entry%%|*}"
  patch_name="${entry##*|}"
  patch_file="${PATCH_DIR}/${patch_name}"
  repo_dir="${LINEAGE_ROOT}/${repo_rel}"

  if git -C "${repo_dir}" apply --reverse --check "${patch_file}" >/dev/null 2>&1; then
    echo "[SKIP] Already applied: ${patch_name} -> ${repo_rel}"
    skipped=$((skipped + 1))
    continue
  fi

  echo "[APPLY] ${patch_name} -> ${repo_rel}"
  git -C "${repo_dir}" apply --check "${patch_file}"
  git -C "${repo_dir}" apply "${patch_file}"
  applied=$((applied + 1))
done

echo "[DONE] Patching complete (applied: ${applied}, skipped: ${skipped}, total: ${#PATCH_ENTRIES[@]})"

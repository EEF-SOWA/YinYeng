#!/usr/bin/env bash
# Build, verify and package the YinYeng AU and VST3 bundles into a macOS .pkg.
#
# The package identifier, bundle layout and install destinations follow the
# 2026-09-24 package recorded in dist/: identifier com.eonaudio.yinyeng.plugins,
# VST3 to /Library/Audio/Plug-Ins/VST3 and AU to /Library/Audio/Plug-Ins/Components.
#
# The repository directory contains an ampersand ("Yin&Yeng"). JUCE's generated
# VST3 post-build command does not quote it, so a build tree configured from the
# real path fails with exit 127 while removing moduleinfo.json. This script
# therefore configures through a symlink whose path has no shell metacharacter.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
# Keep the default source and build paths free of shell metacharacters (e.g. '&') that break JUCE's VST3 post-build.
# Use a deterministic per-checkout symlink path so repeated runs reuse BUILD_DIR without a CMake source mismatch.
NEEDS_CLEAN_PATH=0
case "${PROJECT_DIR}" in
    *[\&\;\(\)\$\`\|\<\>]*) NEEDS_CLEAN_PATH=1 ;;
esac
if [[ "${NEEDS_CLEAN_PATH}" -eq 1 ]]; then
    PATH_HASH="$(printf '%s' "${PROJECT_DIR}" | shasum -a 256 | cut -c1-12)"
    BUILD_DIR="${TMPDIR:-/tmp}/yinyeng-package-build-${PATH_HASH}"
    SYMLINK_DIR="${TMPDIR:-/tmp}/yinyeng-package-src-${PATH_HASH}"
else
    BUILD_DIR="${PROJECT_DIR}/build-package"
    SYMLINK_DIR=""
fi
STAGING_ROOT=""
DIST_DIR="${PROJECT_DIR}/dist"
LINK_DIR="${LINK_DIR:-${HOME}/.local/bin}"
PRODUCT_NAME="YinYeng"
BUNDLE_ID="com.eonaudio.yinyeng"
PACKAGE_ID="com.eonaudio.yinyeng.plugins"
# Single source of truth: the project() version that JUCE stamps into the bundles.
VERSION="$(sed -n 's/^project(YinYeng VERSION \([0-9.]*\).*/\1/p' "${PROJECT_DIR}/CMakeLists.txt")"
[[ -n "${VERSION}" ]] || { echo "cannot read project version from CMakeLists.txt" >&2; exit 1; }
SIGN_MODE="adhoc"
SIGN_IDENTITY="${SIGN_IDENTITY:-}"
SKIP_BUILD=0

usage() {
    cat <<'EOF'
Usage: scripts/package_macos.sh [options]

Build, verify, sign and package the YinYeng AU/VST3 bundles.

Options:
  --build-dir PATH       CMake build directory (default: ./build-package)
  --link-dir PATH        Where to write the convenience pkg links
                         (default: ~/.local/bin)
  --sign MODE            adhoc, developer-id, or none (default: adhoc)
  --identity NAME        Developer ID Application identity
  --skip-build           Use existing build artefacts
  -h, --help             Show this help

ad-hoc signing is for local installation only. Public distribution additionally
requires a Developer ID Application signature and Apple notarization, which this
script does not perform.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir) BUILD_DIR="$2"; shift 2 ;;
        --link-dir) LINK_DIR="$2"; shift 2 ;;
        --sign) SIGN_MODE="$2"; shift 2 ;;
        --identity) SIGN_IDENTITY="$2"; shift 2 ;;
        --skip-build) SKIP_BUILD=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown option: $1" >&2; usage >&2; exit 2 ;;
    esac
done

case "${SIGN_MODE}" in
    adhoc|developer-id|none) ;;
    *) echo "Invalid signing mode: ${SIGN_MODE}" >&2; exit 2 ;;
esac

if [[ "${SIGN_MODE}" == "developer-id" && -z "${SIGN_IDENTITY}" ]]; then
    echo "Developer ID signing requires --identity or SIGN_IDENTITY." >&2
    exit 2
fi

cleanup() {
    [[ -n "${STAGING_ROOT}" ]] && rm -rf "${STAGING_ROOT}"
    [[ -n "${SYMLINK_DIR}" ]] && rm -f "${SYMLINK_DIR}"
}
trap cleanup EXIT

if [[ "${SKIP_BUILD}" -eq 0 ]]; then
    SOURCE_DIR="${PROJECT_DIR}"
    if [[ -n "${SYMLINK_DIR}" ]]; then
        ln -sfn "${PROJECT_DIR}" "${SYMLINK_DIR}"
        SOURCE_DIR="${SYMLINK_DIR}"
    fi
    cmake -S "${SOURCE_DIR}" -B "${BUILD_DIR}" \
        -DCMAKE_BUILD_TYPE=Release \
        -DYINYENG_BUILD_PLUGIN=ON \
        -DYINYENG_ENABLE_WDF=ON \
        -DYINYENG_UNIVERSAL_BUILD=ON \
        -DYINYENG_ENABLE_LTO=ON
    cmake --build "${BUILD_DIR}" --target YinYeng_VST3 YinYeng_AU --parallel
fi

VST3_SOURCE="${BUILD_DIR}/YinYeng_artefacts/Release/VST3/${PRODUCT_NAME}.vst3"
AU_SOURCE="${BUILD_DIR}/YinYeng_artefacts/Release/AU/${PRODUCT_NAME}.component"

for bundle in "${VST3_SOURCE}" "${AU_SOURCE}"; do
    [[ -d "${bundle}" ]] || { echo "Missing plugin bundle: ${bundle}" >&2; exit 1; }
    executable="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' \
        "${bundle}/Contents/Info.plist")"
    [[ -x "${bundle}/Contents/MacOS/${executable}" ]] || {
        echo "Missing executable in bundle: ${bundle}" >&2; exit 1; }
    identifier="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' \
        "${bundle}/Contents/Info.plist")"
    [[ "${identifier}" == "${BUNDLE_ID}" ]] || {
        echo "Unexpected bundle id ${identifier}, expected ${BUNDLE_ID}" >&2
        exit 1; }
    lipo "${bundle}/Contents/MacOS/${executable}" -verify_arch arm64 x86_64 || {
        echo "Universal build required: ${bundle}" >&2
        exit 1
    }
done

STAGING_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/yinyeng-package.XXXXXX")"

STAGE_VST3_DIR="${STAGING_ROOT}/Library/Audio/Plug-Ins/VST3"
STAGE_AU_DIR="${STAGING_ROOT}/Library/Audio/Plug-Ins/Components"
mkdir -p "${STAGE_VST3_DIR}" "${STAGE_AU_DIR}"
ditto "${VST3_SOURCE}" "${STAGE_VST3_DIR}/${PRODUCT_NAME}.vst3"
ditto "${AU_SOURCE}" "${STAGE_AU_DIR}/${PRODUCT_NAME}.component"

# Binary distributions must carry the AGPLv3 license and BSD-3-Clause / SIL OFL notices.
for bundle in "${STAGE_VST3_DIR}/${PRODUCT_NAME}.vst3" \
              "${STAGE_AU_DIR}/${PRODUCT_NAME}.component"; do
    mkdir -p "${bundle}/Contents/Resources"
    cp "${PROJECT_DIR}/LICENSE" "${PROJECT_DIR}/THIRD_PARTY_NOTICES.md" "${bundle}/Contents/Resources/"
done

for bundle in "${STAGE_VST3_DIR}/${PRODUCT_NAME}.vst3" \
              "${STAGE_AU_DIR}/${PRODUCT_NAME}.component"; do
    case "${SIGN_MODE}" in
        adhoc)
            codesign --force --deep --sign - "${bundle}"
            ;;
        developer-id)
            security find-identity -v -p codesigning | grep -F -- "${SIGN_IDENTITY}" >/dev/null || {
                echo "Signing identity not found in keychain: ${SIGN_IDENTITY}" >&2
                exit 1
            }
            codesign --force --deep --options runtime --timestamp \
                --sign "${SIGN_IDENTITY}" "${bundle}"
            ;;
        none) ;;
    esac
    if [[ "${SIGN_MODE}" != "none" ]]; then
        codesign --verify --deep --strict --verbose=2 "${bundle}"
    fi
done

mkdir -p "${DIST_DIR}"
STAMP="$(date +%Y%m%d)"
PKG_PATH="${DIST_DIR}/${PRODUCT_NAME}-${VERSION}-universal-${STAMP}.pkg"
pkgbuild --root "${STAGING_ROOT}" \
    --identifier "${PACKAGE_ID}" \
    --version "${VERSION}" \
    --install-location / \
    "${PKG_PATH}"
shasum -a 256 "${PKG_PATH}" > "${PKG_PATH}.sha256"

# Convenience links so the current package is reachable by a stable name. The
# dated file keeps the archive history; these point at whatever was built last.
if [[ -w "${LINK_DIR}" ]]; then
    ln -sfn "${PKG_PATH}" "${LINK_DIR}/${PRODUCT_NAME}.pkg"
    ln -sfn "${PKG_PATH}" "${LINK_DIR}/${PRODUCT_NAME}-latest.pkg"
    # Checksum line written relative to the link directory so that shasum -c
    # resolves through the link instead of quoting an absolute build path.
    (cd "${LINK_DIR}" && shasum -a 256 "${PRODUCT_NAME}.pkg" \
        > "${PRODUCT_NAME}.pkg.sha256")
    echo "Links:   ${LINK_DIR}/${PRODUCT_NAME}.pkg"
fi

echo "Package:  ${PKG_PATH}"
echo "Checksum: ${PKG_PATH}.sha256"
if [[ "${SIGN_MODE}" == "adhoc" ]]; then
    echo "Signing:  ad-hoc (local installation only; not notarized)"
elif [[ "${SIGN_MODE}" == "developer-id" ]]; then
    echo "Signing:  Developer ID (${SIGN_IDENTITY}); notarization still required"
else
    echo "Signing:  unchanged from build artefacts"
fi

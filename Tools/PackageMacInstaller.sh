#!/usr/bin/env bash
set -euo pipefail

fail() { echo "$1" >&2; exit 1; }

[ "$(uname -s)" = "Darwin" ] || fail "This installer pipeline must run on macOS"
[ $# -ge 4 ] || fail "usage: PackageMacInstaller.sh <artefacts-dir> <installer-identity> <notary-profile> <output.pkg>"

ARTEFACTS=$(cd "$1" && pwd)
INSTALLER_IDENTITY=$2
NOTARY_PROFILE=$3
OUTPUT=$4
PRODUCT=${PRODUCT_NAME:-MultiFX}
VERSION=${RELEASE_VERSION:?RELEASE_VERSION is not set}
PKG_VERSION="${VERSION%%-*}"
MIN_MACOS=${MACOS_MIN_VERSION:?MACOS_MIN_VERSION is not set}

if [ -n "${SIGNING_KEYCHAIN_PASSWORD:-}" ]; then
    security unlock-keychain -p "$SIGNING_KEYCHAIN_PASSWORD" "${SIGNING_KEYCHAIN:?SIGNING_KEYCHAIN is not set}"
fi

[ -n "$INSTALLER_IDENTITY" ] || fail "Installer identity must not be empty"
security find-identity -v | grep -F "$INSTALLER_IDENTITY" >/dev/null \
    || fail "Installer identity was not found in the keychain"

VST3="$ARTEFACTS/VST3/$PRODUCT.vst3"
AU="$ARTEFACTS/AU/$PRODUCT.component"

for bundle in "$VST3" "$AU"; do
    [ -e "$bundle" ] || fail "Missing artifact $bundle"
    codesign --verify --strict --verbose=2 "$bundle" || fail "Unsigned artifact $bundle"
    xcrun stapler validate "$bundle" >/dev/null || fail "Unstapled artifact $bundle"
done

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/roots/vst3" "$WORK/roots/au" "$WORK/components"

ditto "$VST3" "$WORK/roots/vst3/$(basename "$VST3")"
ditto "$AU" "$WORK/roots/au/$(basename "$AU")"

build_component() {
    local plist="$WORK/$1.plist"
    # Installer moves a relocatable bundle onto any installed one with its identifier,
    # and the VST3 and the AU share one.
    pkgbuild --analyze --root "$WORK/roots/$1" "$plist" >/dev/null
    local i=0
    while plutil -extract "$i" xml1 -o - "$plist" >/dev/null 2>&1; do
        plutil -replace "$i.BundleIsRelocatable" -bool NO "$plist"
        [ "$(plutil -extract "$i.BundleIsRelocatable" raw -o - "$plist")" = false ] \
            || fail "Could not mark the $1 payload as fixed in place"
        i=$((i + 1))
    done
    [ "$i" -gt 0 ] || fail "No bundle found in the $1 payload"
    pkgbuild --identifier "com.ivandecarolis.multifx.$1" \
        --version "$PKG_VERSION" \
        --root "$WORK/roots/$1" \
        --component-plist "$plist" \
        --install-location "$2" \
        "$WORK/components/$1.pkg" >/dev/null
}

build_component vst3 "/Library/Audio/Plug-Ins/VST3"
build_component au "/Library/Audio/Plug-Ins/Components"

cat > "$WORK/distribution.xml" <<DISTRIBUTION
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>$PRODUCT $VERSION</title>
    <organization>com.ivandecarolis</organization>
    <options customize="always" require-scripts="false" hostArchitectures="x86_64,arm64"/>
    <allowed-os-versions><os-version min="$MIN_MACOS"/></allowed-os-versions>
    <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
    <choices-outline>
        <line choice="vst3"/>
        <line choice="au"/>
    </choices-outline>
    <choice id="vst3" title="VST3" description="Installs into /Library/Audio/Plug-Ins/VST3">
        <pkg-ref id="com.ivandecarolis.multifx.vst3"/>
    </choice>
    <choice id="au" title="Audio Unit" description="Installs into /Library/Audio/Plug-Ins/Components">
        <pkg-ref id="com.ivandecarolis.multifx.au"/>
    </choice>
    <pkg-ref id="com.ivandecarolis.multifx.vst3" version="$PKG_VERSION">vst3.pkg</pkg-ref>
    <pkg-ref id="com.ivandecarolis.multifx.au" version="$PKG_VERSION">au.pkg</pkg-ref>
</installer-gui-script>
DISTRIBUTION

rm -f "$OUTPUT"
productbuild --distribution "$WORK/distribution.xml" \
    --package-path "$WORK/components" \
    --sign "$INSTALLER_IDENTITY" \
    --timestamp \
    "$OUTPUT" >/dev/null

pkgutil --check-signature "$OUTPUT" >/dev/null || fail "Installer signature verification failed"

result=$(xcrun notarytool submit "$OUTPUT" --keychain-profile "$NOTARY_PROFILE" \
    --wait --timeout 25m --output-format json) || true
echo "$result"

SUBMISSION=$(echo "$result" | grep -oE '[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}' | head -n 1)
if ! echo "$result" | grep -qE '"status"[[:space:]]*:[[:space:]]*"Accepted"'; then
    [ -n "$SUBMISSION" ] && xcrun notarytool log "$SUBMISSION" --keychain-profile "$NOTARY_PROFILE" || true
    fail "Notarization failed for the installer"
fi

# The ticket can lag a few seconds behind acceptance on Apple's CDN.
for attempt in 1 2 3 4 5; do
    xcrun stapler staple "$OUTPUT" && break
    [ "$attempt" = 5 ] && fail "Stapling failed for the installer"
    sleep 15
done

xcrun stapler validate "$OUTPUT"
spctl --assess --type install --verbose=4 "$OUTPUT"

shasum -a 256 "$OUTPUT"

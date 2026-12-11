#!/usr/bin/env bash
set -euo pipefail

fail() { echo "$1" >&2; exit 1; }

[ "$(uname -s)" = "Darwin" ] || fail "Signing must run on macOS"
[ $# -ge 3 ] || fail "usage: SignAndNotarizeMac.sh <artefacts-dir> <signing-identity> <notary-profile>"

ARTEFACTS=$(cd "$1" && pwd)
SIGNING_IDENTITY=$2
NOTARY_PROFILE=$3
PRODUCT=${PRODUCT_NAME:-MultiFX}

VST3="$ARTEFACTS/VST3/$PRODUCT.vst3"
AU="$ARTEFACTS/AU/$PRODUCT.component"

for bundle in "$VST3" "$AU"; do
    [ -e "$bundle" ] || fail "Missing artifact $bundle"
done

if [ -n "${SIGNING_KEYCHAIN_PASSWORD:-}" ]; then
    security unlock-keychain -p "$SIGNING_KEYCHAIN_PASSWORD" "${SIGNING_KEYCHAIN:?SIGNING_KEYCHAIN is not set}"
fi

security find-identity -v -p codesigning | grep -F "$SIGNING_IDENTITY" >/dev/null \
    || fail "Signing identity was not found in the keychain"

for bundle in "$VST3" "$AU"; do
    if ! codesign --force --options runtime --timestamp --sign "$SIGNING_IDENTITY" "$bundle"; then
        security list-keychains -d user || true
        security default-keychain -d user || true
        [ -n "${SIGNING_KEYCHAIN:-}" ] && security show-keychain-info "$SIGNING_KEYCHAIN" || true
        fail "codesign failed for $(basename "$bundle")"
    fi
    codesign --verify --strict --verbose=2 "$bundle"
done

NOTARY_DIR=$(mktemp -d)
trap 'rm -rf "$NOTARY_DIR"' EXIT
mkdir -p "$NOTARY_DIR/$PRODUCT"

for bundle in "$VST3" "$AU"; do
    ditto "$bundle" "$NOTARY_DIR/$PRODUCT/$(basename "$bundle")"
done

ARCHIVE="$NOTARY_DIR/$PRODUCT.zip"
ditto -c -k --keepParent "$NOTARY_DIR/$PRODUCT" "$ARCHIVE"

# --timeout is essential: without it a stalled submission waits forever and the
# job only ends when the runner is killed.
result=$(xcrun notarytool submit "$ARCHIVE" --keychain-profile "$NOTARY_PROFILE" \
    --wait --timeout 25m --output-format json) || true
echo "$result"

SUBMISSION=$(echo "$result" | grep -oE '[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}' | head -n 1)
if ! echo "$result" | grep -qE '"status"[[:space:]]*:[[:space:]]*"Accepted"'; then
    [ -n "$SUBMISSION" ] && xcrun notarytool log "$SUBMISSION" --keychain-profile "$NOTARY_PROFILE" || true
    fail "Notarization was not accepted"
fi

# The ticket can lag a few seconds behind acceptance on Apple's CDN.
for bundle in "$VST3" "$AU"; do
    for attempt in 1 2 3 4 5; do
        xcrun stapler staple "$bundle" && break
        [ "$attempt" = 5 ] && fail "Stapling failed for $(basename "$bundle")"
        sleep 15
    done
    xcrun stapler validate "$bundle"
done

for bundle in "$VST3" "$AU"; do
    spctl --assess --type open --context context:primary-signature --verbose=4 "$bundle"
done

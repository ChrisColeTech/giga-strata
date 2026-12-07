#!/usr/bin/env bash
# Checks out the fork's llama.cpp at the server pin, ready for scripts/build-server.sh. One pin
# for every platform: scripts/server-release.txt names the fork release Windows downloads
# (llama-server-<commit>), and macOS and Linux build that same commit from source.
#   No checkout yet  clones the fork (blobless, so only the pinned tree is downloaded) and
#                    checks out the pin.
#   A checkout       fetches and checks out the pin, unless it has uncommitted changes.
# Usage: scripts/fetch-server-source.sh
# Fork:  GIGA_STRATA_FORK_DIR overrides <root>/third_party/llama.cpp-upstream
set -uo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

FORK="${GIGA_STRATA_FORK_DIR:-$ROOT/third_party/llama.cpp-upstream}"
URL="https://github.com/ChrisColeTech/llama.cpp"
BRANCH="giga-strata"
PIN_TAG="$(tr -d '[:space:]' <"$SCRIPT_DIR/server-release.txt")"
PIN="${PIN_TAG#llama-server-}"
if [ -z "$PIN" ] || [ "$PIN" = "$PIN_TAG" ]; then
    echo "[SERVER-SOURCE] FAILED - scripts/server-release.txt should read llama-server-<commit>, not \"$PIN_TAG\""
    exit 1
fi

if [ ! -d "$FORK/.git" ]; then
    git clone -q --filter=blob:none --no-checkout -b "$BRANCH" "$URL" "$FORK" || {
        echo "[SERVER-SOURCE] FAILED - git clone $URL"; exit 1;
    }
else
    if [ -n "$(git -C "$FORK" status --porcelain --untracked-files=no)" ]; then
        echo "[SERVER-SOURCE] FAILED - \"$FORK\" has uncommitted changes; commit or stash them first"
        exit 1
    fi
    git -C "$FORK" fetch -q "$URL" "$BRANCH" || { echo "[SERVER-SOURCE] FAILED - git fetch $URL"; exit 1; }
fi

git -C "$FORK" -c advice.detachedHead=false checkout -q "$PIN" || {
    echo "[SERVER-SOURCE] FAILED - commit $PIN is not on the fork's $BRANCH branch"; exit 1;
}
echo "[SERVER-SOURCE] SUCCESS - $FORK at $(git -C "$FORK" rev-parse --short=12 HEAD) ($PIN_TAG)"

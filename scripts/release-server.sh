#!/usr/bin/env bash
# Reuse a server across app releases. Only a confirmed missing asset on main
# permits a build; a failed lookup, corrupt archive or wrong pin must fail CI.
set -euo pipefail
tag="$(tr -d '[:space:]' < scripts/server-release.txt)"
[[ "$tag" =~ ^llama-server-[0-9a-f]{12}$ ]] || { echo "Invalid server pin: $tag" >&2; exit 1; }
asset="${2:?expected server archive name}"
archive="$RUNNER_TEMP/$asset"
check_server() {
    test -x "$1/llama-server"
    grep -Eq "^commit: ${tag#llama-server-}[0-9a-f]{28}$" "$1/BUILD_INFO.txt" || {
        echo "Server metadata does not match $tag" >&2
        exit 1
    }
}

case "$1" in
    download)
        digest="$(gh api "repos/$GITHUB_REPOSITORY/releases/tags/$tag" \
            --jq ".assets[] | select(.name == \"$asset\") | .digest")"
        if [[ -z "$digest" ]]; then
            if [[ "$GITHUB_REF" != refs/heads/main ]]; then
                echo "$asset missing on $tag; run Release on main to populate it." >&2
                exit 1
            fi
            echo "missing=true" >> "$GITHUB_OUTPUT"
            exit 0
        fi
        [[ "$digest" =~ ^sha256:[0-9a-f]{64}$ ]] || { echo "Missing SHA-256 for $asset" >&2; exit 1; }
        gh release download "$tag" --pattern "$asset" --dir "$RUNNER_TEMP"
        echo "${digest#sha256:}  $archive" | shasum -a 256 -c -
        dir="$(mktemp -d "$RUNNER_TEMP/server.XXXXXXXX")"
        tar -xzf "$archive" -C "$dir"
        check_server "$dir"
        echo "GIGA_STRATA_RELEASE_SERVER=$dir" >> "$GITHUB_ENV"
        ;;
    publish)
        [[ "$GITHUB_REF" == refs/heads/main ]] || exit 1
        check_server "$3"
        COPYFILE_DISABLE=1 tar -czf "$archive" -C "$3" .
        gh release upload "$tag" "$archive"
        ;;
    *) echo "Expected download or publish" >&2; exit 1 ;;
esac

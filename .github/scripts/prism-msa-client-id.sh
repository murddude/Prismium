#!/usr/bin/env bash
set -euo pipefail

if [[ "${PRIVATE_REPOSITORY:-}" != true ]]; then
    echo "The Prism Launcher client ID is limited to private builds." >&2
    exit 1
fi

git fetch --no-tags --depth=1 https://github.com/PrismLauncher/PrismLauncher.git refs/tags/12.0.0 >&2
release=$(git rev-parse 'FETCH_HEAD^{commit}')
if [[ "$release" != 9e44e925e7c8b16e2935de3e6878483afef8b032 ]]; then
    echo "Could not verify the official Prism Launcher 12.0.0 commit." >&2
    exit 1
fi

client_id=$(git show "${release}:CMakeLists.txt" | sed -nE 's/^set\(Launcher_MSA_CLIENT_ID "([a-f0-9-]+)" CACHE STRING .*/\1/p')
if [[ ! "$client_id" =~ ^[a-f0-9]{8}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{4}-[a-f0-9]{12}$ ]]; then
    echo "Microsoft OAuth client ID is missing from the upstream build configuration." >&2
    exit 1
fi
printf '%s\n' "$client_id"

#!/bin/sh
# Builds hotswap and runs the e2e test in a Linux container.
# usage : tests/docker/test.sh [linux/arm64|linux/amd64]
set -eu
PLATFORM=${1:-linux/$(uname -m | sed 's/x86_64/amd64/; s/aarch64/arm64/')}
HERE=$(cd "$(dirname "$0")/../.." && pwd)
TAG=hotswap-dev:$(echo "$PLATFORM" | tr '/' '-')

docker build -q --platform "$PLATFORM" -t "$TAG" "$HERE/tests/docker" >/dev/null
docker run --rm --platform "$PLATFORM" -v "$HERE:/src:ro" "$TAG" sh -c '
    set -e
    uname -m
    cmake -S /src -B /tmp/build -DCMAKE_BUILD_TYPE=Debug >/dev/null
    cmake --build /tmp/build -j 2>&1 | grep -E "error|warning" || true
    /tmp/build/hotswap_unit_tests
    /src/tests/e2e.sh /tmp/build/hotswap /src
'

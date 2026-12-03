#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
g++ -std=c++20 -O1 -g -Wall -Wextra -Werror -pthread -fsanitize=address,undefined \
  -fno-sanitize-recover=all -I corpus/downloader \
  toolchain/test_gh_chunk_pipeline.cpp -o "$work/test"
# Bounded wait if a scheduler regression deadlocks a fixture.
timeout 45s "$work/test"

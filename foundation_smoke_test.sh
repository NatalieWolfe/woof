#!/usr/bin/env bash
set -euo pipefail

if [[ ! -f "MODULE.bazel" ]]; then
  echo "Missing MODULE.bazel" >&2
  exit 1
fi

if [[ ! -f ".bazelversion" ]]; then
  echo "Missing .bazelversion" >&2
  exit 1
fi

grep -q 'name = "woof"' MODULE.bazel
grep -q '^9\.4\.0$' .bazelversion

#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -ne 2 ]; then
  echo "Expected 2 manifest artifacts (.textproto and .pb), got $#" >&2
  exit 1
fi

TEXTPROTO=""
PB_FILE=""
for arg in "$@"; do
  case "$arg" in
    *.manifest.textproto) TEXTPROTO="$arg" ;;
    *.manifest.pb) PB_FILE="$arg" ;;
    *)
      echo "Unexpected manifest artifact: $arg" >&2
      exit 1
      ;;
  esac
done

if [ -z "$TEXTPROTO" ] || [ ! -s "$TEXTPROTO" ]; then
  echo "Missing or empty .manifest.textproto: $TEXTPROTO" >&2
  exit 1
fi

if [ -z "$PB_FILE" ] || [ ! -s "$PB_FILE" ]; then
  echo "Missing or empty .manifest.pb: $PB_FILE" >&2
  exit 1
fi

case "$(basename "$TEXTPROTO")" in
  node.manifest.textproto) ;;
  *)
    echo "Expected 'node.manifest.textproto', got $TEXTPROTO" >&2
    exit 1
    ;;
esac

grep -qF 'package: "//service/tests"' "$TEXTPROTO"
grep -qF 'type: EXECUTABLE' "$TEXTPROTO"
grep -qF 'service: "woof.service.tests.TestService"' "$TEXTPROTO"
grep -qF 'declared_flags: "test_prefix"' "$TEXTPROTO"

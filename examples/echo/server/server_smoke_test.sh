#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -ne 1 ]; then
  echo "Expected server binary path argument, got $#" >&2
  exit 1
fi

# Check the output binary is executable.
SERVER_BIN="$1"
if [ ! -x "$SERVER_BIN" ]; then
  echo "Server binary is not executable: $SERVER_BIN" >&2
  exit 1
fi

# Check that all expected flags are present.
HELP_OUT=$("$SERVER_BIN" --help)
echo "$HELP_OUT" | grep -qF -- "--listen_address"
echo "$HELP_OUT" | grep -qF -- "--port"
echo "$HELP_OUT" | grep -qF -- "--out_prefix"

# Attempt to start the server.
LOG_FILE="${TEST_TMPDIR:-/tmp}/echo_server_smoke.log"
"$SERVER_BIN" --listen_address=127.0.0.1 --port=0 >"$LOG_FILE" 2>&1 &
SERVER_PID=$!

cleanup() {
  if kill -0 "$SERVER_PID" 2>/dev/null; then
    kill -KILL "$SERVER_PID" 2>/dev/null || true
    wait "$SERVER_PID" 2>/dev/null || true
  fi
}
trap cleanup EXIT

# Wait for server to announce it is listening.
LISTEN_PATTERN="woof::server listening on 127.0.0.1:"
READY=0
for _ in $(seq 1 100); do
  if grep -qF "$LISTEN_PATTERN" "$LOG_FILE" 2>/dev/null; then
    READY=1
    break
  fi
  if ! kill -0 "$SERVER_PID" 2>/dev/null; then
    echo "Server exited prematurely. Log:" >&2
    cat "$LOG_FILE" >&2
    exit 1
  fi
  sleep 0.05
done

if [ "$READY" -ne 1 ]; then
  echo "Timed out waiting for server to listen. Log:" >&2
  cat "$LOG_FILE" >&2
  exit 1
fi

# Check that the server gracefully shuts down.
kill -TERM "$SERVER_PID"
wait "$SERVER_PID"
EXIT_CODE=$?
if [ "$EXIT_CODE" -ne 0 ]; then
  echo "Server exited with non-zero status $EXIT_CODE on SIGTERM. Log:" >&2
  cat "$LOG_FILE" >&2
  exit 1
fi

grep -qF "woof::server shut down cleanly." "$LOG_FILE"

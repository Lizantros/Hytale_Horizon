#!/usr/bin/env bash
# The log and what remains of it after a crash. With SANITIZE=thread the threads are watched instead.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
mkdir "$stage/mod"
# Address checks would catch the crash that this test makes on purpose, before the mod does.
"${CC:-cc}" -std=gnu11 -g -Wall -Wextra -Wno-unused-parameter -fsanitize="${SANITIZE:-undefined}" "-I$root/src" "$root/tests/log.c" "$root"/src/core/{crash,files}.c \
    -o "$stage/log" -ldl -lpthread
echo 'race:log_last_words' > "$stage/known" # after a crash there is no waiting for other threads
TSAN_OPTIONS="handle_segv=0:halt_on_error=1:suppressions=$stage/known" "$stage/log" "$stage/mod"

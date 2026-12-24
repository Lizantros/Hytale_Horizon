#!/usr/bin/env bash
# Looks for bugs without running anything: every warning of the compiler, its analysis of all ways
# through each function, and cppcheck. Needs gcc 13 or later, cppcheck, shellcheck and cairo.
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
cd "$root"
mapfile -t sources < <(find src/{core,gl,hook,horizons,menu,canvas} -name '*.c' | LC_ALL=C sort)
read -ra cairo <<< "$(pkg-config --cflags cairo)"
flags=(-std=gnu11 -O2 -fanalyzer -Werror -Wall -Wextra -Wshadow -Wformat=2 -Wnull-dereference -Wno-unused-parameter
       -Wno-missing-field-initializers -Isrc -Isrc/khronos)
status=0
printf '%s\0' "${sources[@]}" | xargs -0 -P "$(nproc)" -I{} sh -c 'case $1 in src/canvas/*) set -- "$@" -Isrc/canvas ;; esac; one=$1; shift; gcc "$@" -c "$one" -o /dev/null' sh {} "${flags[@]}" "${cairo[@]}" || status=1
# A name or a cast that the macros build looks wrong only to cppcheck.
cppcheck -q -j "$(nproc)" --error-exitcode=1 --enable=warning,performance,portability --std=c11 -Isrc -Isrc/khronos -Isrc/canvas \
    --suppress=missingIncludeSystem --suppress='*:src/khronos/*' --suppress=CastIntegerToAddressAtReturn "${sources[@]}" || status=1
shellcheck -S warning ./*.sh addon/*.sh tests/*.sh tools/*.sh installers/macos/*.sh || status=1
# The player's log must say of everything that fails that it is a problem, or nobody finds it.
if grep -rnE 'log(_line)?\("[^"]*(cannot|missing |failed|broken)' src --include=*.c; then
    echo 'Begin these messages with PROBLEM (core/log.h).'; status=1
fi
[[ $status == 0 ]] && echo 'PASS: check'
exit $status

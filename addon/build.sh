#!/usr/bin/env bash
# Builds build/addon/Horizon-LandAhead.jar, which makes land ahead inside solo worlds. Needs a JDK of 21 or later.
# api/ holds the names of the few things of the game's server that it uses, to compile against: none of its code.
# With `test` it runs the tests as well.
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
out=$here/../build/addon
stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
mkdir -p "$out" "$stage/api" "$stage/main" "$stage/test"
# The machines of GitHub have several, and an older one comes first.
java=${JAVA_HOME_21_X64:-${JAVA_HOME_21_arm64:-${JAVA_HOME:-}}}
PATH=${java:+$java/bin:}$PATH
compile() { # folder of the sources, where to, other options
    find "$here/$1" -name '*.java' | sed 's/.*/"&"/' > "$stage/sources.txt"
    javac -encoding UTF-8 --release 21 -d "$stage/$2" "${@:3}" "@$stage/sources.txt"
}
compile api api
compile src main -Xlint:all,-classfile -Werror -cp "$stage/api"
if [[ ${1:-} == test ]]; then
    compile test test -cp "$stage/api:$stage/main"
    java -ea -cp "$stage/test:$stage/main:$stage/api" horizon.ahead.AddonTest "$stage/addon" # test/com stands in for the game
    java -ea -cp "$stage/api:$stage/main:$stage/test" horizon.ahead.LandTest "${2:-$stage/land}"
fi
cp "$here/manifest.json" "$stage/main/"
jar --create --file "$out/Horizon-LandAhead.jar" --date=2026-01-01T00:00:00Z -C "$stage/main" .
echo "Built $out/Horizon-LandAhead.jar"

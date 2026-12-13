#!/usr/bin/env bash
# Static analysis of the portable sources and the Linux backends, run by `just lint` in an Ubuntu
# container with the repository at /src. Configures the Linux build only for its compile database,
# then runs cppcheck (bugs, unused functions) and clang-tidy (checks in .clang-tidy, including
# unused includes). Exits 1 when either reports anything.
set -u
src=/tmp/src
build=/tmp/lint

# Work on a copy: reading a Docker Desktop bind mount from many processes at once can stall
mkdir -p "$src"
tar -C /src --exclude=./build --exclude=./x64 --exclude=./dual-screensaver/x64 --exclude=./.git \
    --exclude=./dist --exclude=./temp --exclude=./jscpd-report -cf - . | tar -C "$src" -xf -

cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON >/dev/null || exit 1

# A compile database of our own files only: SDL's sources are generated during the build, which lint skips
python3 - "$build" "$src" <<'PY'
import json, sys
build, src = sys.argv[1], sys.argv[2]
db = json.load(open(build + "/compile_commands.json"))
own = [e for e in db if e["file"].startswith((src + "/dual-screensaver/", src + "/tests/"))]
json.dump(own, open(build + "/own_commands.json", "w"))
PY

status=0

echo "==> cppcheck"
cppcheck --quiet --project="$build/own_commands.json" \
    --enable=warning,performance,portability,unusedFunction --inline-suppr \
    --suppress=missingIncludeSystem --suppress=unmatchedSuppression --suppress='*:/tmp/*' --suppress='*:*/_deps/*' \
    --relative-paths="$src" --error-exitcode=1 --template='{file}:{line}: {severity} ({id}): {message}' \
    || status=1

echo "==> clang-tidy"
run-clang-tidy -quiet -p "$build" -config-file="$src/.clang-tidy" \
    -header-filter="^$src/dual-screensaver/" "^$src/(dual-screensaver|tests)/" 2>/dev/null \
    | grep -E "^$src/.*(warning|error):" | grep -v 'no header providing' | sort -u > /tmp/tidy.txt
sed "s#^$src/##" /tmp/tidy.txt
[ -s /tmp/tidy.txt ] && status=1

[ $status -eq 0 ] && echo "==> lint clean"
exit $status

#!/usr/bin/env bash
# Check the Control Service paths registered in compiled application code.
#
# Every entry is in a section named ".controlservice.<path>", see
# docs/protocol/control-service-design.md. The paths are read from the section
# names of the given object files or static libraries. The check fails if a
# path has bad syntax or is registered more than once.
#
# Usage: check-control-paths.sh <readelf> <file>...
set -euo pipefail

if [ "$#" -lt 2 ]; then
    echo "usage: $0 <readelf> <file>..." >&2
    exit 2
fi

readelf="$1"
shift

# One line per section: "<size in hex> <path>".
sections="$("$readelf" -S -W "$@" |
    sed -n -E 's/^ *\[ *[0-9]+\] \.controlservice\.(.*) +PROGBITS +[0-9a-f]+ +[0-9a-f]+ +([0-9a-f]+) .*$/\2 \1/p')"

if [ -z "$sections" ]; then
    echo "control paths: none registered"
    exit 0
fi

failed=0
segment='[A-Za-z0-9][A-Za-z0-9_]*'
paths="$(printf '%s\n' "$sections" | sed -E 's/^[0-9a-f]+ //; s/ +$//')"

bad_syntax="$(printf '%s\n' "$paths" | grep -v -E "^${segment}(\.${segment})*\$" || true)"
if [ -n "$bad_syntax" ]; then
    printf '%s\n' "$bad_syntax" | sort -u | while IFS= read -r path; do
        echo "error: control path '$path' has bad syntax" >&2
    done
    failed=1
fi

duplicates="$(printf '%s\n' "$paths" | sort | uniq -d)"

# Two entries with the same path in one file share one section, which is then
# larger than the others. The smallest section holds exactly one entry.
entry_size="$(printf '%s\n' "$sections" | cut -d' ' -f1 | sort | head -n 1)"
oversized="$(printf '%s\n' "$sections" |
    grep -v -E "^${entry_size} " | sed -E 's/^[0-9a-f]+ //; s/ +$//' || true)"

duplicates="$(printf '%s\n%s\n' "$duplicates" "$oversized" | sed '/^$/d' | sort -u)"
if [ -n "$duplicates" ]; then
    printf '%s\n' "$duplicates" | while IFS= read -r path; do
        echo "error: control path '$path' is registered more than once" >&2
    done
    failed=1
fi

if [ "$failed" -ne 0 ]; then
    exit 1
fi

echo "control paths: $(printf '%s\n' "$paths" | wc -l | tr -d ' ') registered, all valid and unique"

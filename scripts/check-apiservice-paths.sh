#!/usr/bin/env bash
# Check the API Service paths registered in compiled application code.
#
# Every entry is in a section named ".apiservice.<path>". The paths are 
# read from the section names of the given object files or static libraries.
# The check fails if any of these conditions fail:
#  - A path has bad syntax
#  - A path is registered more than once
#  - A section is not a multiple of the entry size
#
# <entry_size> is sizeof(apiservice_entry_t) in bytes for the target the
# files were compiled for: 24 on the firmware target, 48 on a 64-bit host.
#
# Usage: check-apiservice-paths.sh <readelf> <entry_size> <file>...
set -euo pipefail

if [ "$#" -lt 3 ]; then
    echo "usage: $0 <readelf> <entry_size> <file>..." >&2
    exit 2
fi

readelf="$1"
entry_size="$2"
shift 2

if ! [[ "$entry_size" =~ ^[1-9][0-9]*$ ]]; then
    echo "error: entry size '$entry_size' is not a positive integer" >&2
    exit 2
fi

# One line per section: "<size in hex> <path>".
sections="$("$readelf" -S -W "$@" |
    sed -n -E 's/^ *\[ *[0-9]+\] \.apiservice\.(.*) +PROGBITS +[0-9a-f]+ +[0-9a-f]+ +([0-9a-f]+) .*$/\2 \1/p')"

if [ -z "$sections" ]; then
    echo "API Service paths: none registered"
    exit 0
fi

failed=0
segment='[A-Za-z0-9][A-Za-z0-9_]*'
paths="$(printf '%s\n' "$sections" | sed -E 's/^[0-9a-f]+ //; s/ +$//')"

bad_syntax="$(printf '%s\n' "$paths" | grep -v -E "^${segment}(\.${segment})*\$" || true)"
if [ -n "$bad_syntax" ]; then
    printf '%s\n' "$bad_syntax" | sort -u | while IFS= read -r path; do
        echo "error: API Service path '$path' has bad syntax" >&2
    done
    failed=1
fi

duplicates="$(printf '%s\n' "$paths" | sort | uniq -d)"

# Two entries with the same path in one file share one section, which then
# holds more than one entry.
oversized=""
while read -r size path; do
    bytes=$((16#$size))
    if [ $((bytes % entry_size)) -ne 0 ]; then
        echo "error: API Service path '$path' has a section of $bytes bytes, which is not a multiple of the entry size $entry_size" >&2
        failed=1
    elif [ "$bytes" -gt "$entry_size" ]; then
        oversized="$oversized$path"$'\n'
    fi
done <<< "$sections"

duplicates="$(printf '%s\n%s\n' "$duplicates" "$oversized" | sed '/^$/d' | sort -u)"
if [ -n "$duplicates" ]; then
    printf '%s\n' "$duplicates" | while IFS= read -r path; do
        echo "error: API Service path '$path' is registered more than once" >&2
    done
    failed=1
fi

if [ "$failed" -ne 0 ]; then
    exit 1
fi

echo "API Service paths: $(printf '%s\n' "$paths" | wc -l | tr -d ' ') registered, all valid and unique"

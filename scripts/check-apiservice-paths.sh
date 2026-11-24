#!/usr/bin/env bash
# Check the API Service paths registered in compiled application code.
#
# Every state entry is in a section named ".apiservice_state.<path>", and
# every command entry in a section named ".apiservice_cmd.<path>". The paths
# are read from the section names of the given object files or static
# libraries. States and commands are checked separately. The check fails if
# any of these conditions fail, for the states or for the commands:
#  - A path has bad syntax
#  - A path is registered more than once
#  - A section is not a multiple of the entry size
# A path that is registered both as a state and as a command is allowed.
#
# <state_entry_size> is sizeof(apiservice_state_entry_t) and
# <cmd_entry_size> is sizeof(apiservice_cmd_entry_t) in bytes for the target
# the files were compiled for: 24 and 20 on the firmware target, 48 and 40 on
# a 64-bit host.
#
# Usage: check-apiservice-paths.sh <readelf> <state_entry_size> <cmd_entry_size> <file>...
set -euo pipefail

if [ "$#" -lt 4 ]; then
    echo "usage: $0 <readelf> <state_entry_size> <cmd_entry_size> <file>..." >&2
    exit 2
fi

readelf="$1"
state_entry_size="$2"
cmd_entry_size="$3"
shift 3

for size in "$state_entry_size" "$cmd_entry_size"; do
    if ! [[ "$size" =~ ^[1-9][0-9]*$ ]]; then
        echo "error: entry size '$size' is not a positive integer" >&2
        exit 2
    fi
done

section_table="$("$readelf" -S -W "$@")"
segment='[A-Za-z0-9][A-Za-z0-9_]*'
failed=0

# check <kind> <section prefix without the dots> <entry size>
# Checks the paths of one kind and sets count to their number.
check() {
    local kind="$1"
    local prefix="$2"
    local entry_size="$3"
    local sections paths bad_syntax duplicates oversized size path bytes

    count=0

    # One line per section: "<size in hex> <path>".
    sections="$(printf '%s\n' "$section_table" |
        sed -n -E 's/^ *\[ *[0-9]+\] \.'"$prefix"'\.(.*) +PROGBITS +[0-9a-f]+ +[0-9a-f]+ +([0-9a-f]+) .*$/\2 \1/p')"

    if [ -z "$sections" ]; then
        return
    fi

    paths="$(printf '%s\n' "$sections" | sed -E 's/^[0-9a-f]+ //; s/ +$//')"
    count="$(printf '%s\n' "$paths" | wc -l | tr -d ' ')"

    bad_syntax="$(printf '%s\n' "$paths" | grep -v -E "^${segment}(\.${segment})*\$" || true)"
    if [ -n "$bad_syntax" ]; then
        printf '%s\n' "$bad_syntax" | sort -u | while IFS= read -r path; do
            echo "error: API Service $kind path '$path' has bad syntax" >&2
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
            echo "error: API Service $kind path '$path' has a section of $bytes bytes, which is not a multiple of the entry size $entry_size" >&2
            failed=1
        elif [ "$bytes" -gt "$entry_size" ]; then
            oversized="$oversized$path"$'\n'
        fi
    done <<< "$sections"

    duplicates="$(printf '%s\n%s\n' "$duplicates" "$oversized" | sed '/^$/d' | sort -u)"
    if [ -n "$duplicates" ]; then
        printf '%s\n' "$duplicates" | while IFS= read -r path; do
            echo "error: API Service $kind path '$path' is registered more than once" >&2
        done
        failed=1
    fi
}

check state apiservice_state "$state_entry_size"
states="$count"
check command apiservice_cmd "$cmd_entry_size"
commands="$count"

if [ "$failed" -ne 0 ]; then
    exit 1
fi

if [ "$states" -eq 0 ] && [ "$commands" -eq 0 ]; then
    echo "API Service paths: none registered"
    exit 0
fi

echo "API Service paths: $states states and $commands commands registered, all valid and unique"

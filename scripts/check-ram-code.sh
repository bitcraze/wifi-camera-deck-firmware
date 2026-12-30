#!/usr/bin/env bash
# Check that the functions the linker script puts in RAM are in RAM.
#
# The linker script lists them by section name, ".text.<function>". A name that
# no longer matches, for example after an SDK update, goes to flash without a
# message from the linker, and the video stream gets slower.
#
# Usage: check-ram-code.sh <nm> <linker_script> <elf>
set -euo pipefail

if [ "$#" -ne 3 ]; then
    echo "usage: $0 <nm> <linker_script> <elf>" >&2
    exit 2
fi

symbols=$("$1" "$3")
listed=$(sed -n 's/^ *\*(\.text\.\([^ *)]*\))$/\1/p' "$2")
if [ -z "$listed" ]; then
    echo "error: no functions found in $2" >&2
    exit 1
fi

# The addresses have the same number of digits, so they compare as text.
awk '
    NR == FNR { listed[$1] = 1; next }
    $3 == "__tcm_code_start__" { start = $1 }
    $3 == "__tcm_code_end__" { end = $1 }
    $2 ~ /^[tTwW]$/ && ($3 in listed) { addresses[$3] = addresses[$3] " " $1 }
    END {
        for (name in listed) {
            found = 0
            count = split(addresses[name], address, " ")
            for (i = 1; i <= count; i++) {
                if (address[i] "" >= start "" && address[i] "" < end "") {
                    found = 1
                }
            }
            if (!found) {
                print "error: not in RAM: " name
                failed = 1
            }
        }
        exit failed
    }' <(printf '%s\n' "$listed") <(printf '%s\n' "$symbols") >&2

#!/usr/bin/env bash
# CI (architecture.md, Testing): the zips link without Zig's build. Unzips
# <zip>, and with each line of its README that starts with <command> links
# tests/build/zip.c as the line's game.c, swapping <command> for <toolchain>
# when given, and runs the program beside the zip's dynamic libraries.
# RUN goes before the program, such as an emulator; RUN=none only links.
# check-zip (build.zig's addZip) links the same lines with zig cc.
#
#   tests/build/zip_links.sh <zip> <command> [<toolchain>]
#
# Fails on the first line that fails, and when no line starts with <command>.
set -euo pipefail
shopt -s nullglob

zip=$1
command=$2
toolchain=${3:-$2}
program=$(cd "$(dirname "$0")" && pwd)/zip.c
work=$(mktemp -d)
cp "$zip" "$work/cog.zip"
# Relative paths alone, which Windows' own programs read as Git Bash does.
cd "$work"
unzip -q cog.zip -d zip
cd zip
# The line names game.c, beside include/ and lib/.
cp "$program" game.c

count=0
while IFS= read -r line; do
    line=${line#    }
    [[ $line == "$command "* ]] || continue
    args=${line#"$command "}
    # Linked statically, the program reaches wgpu-native too (tests/build/zip.c).
    if [[ " $args " == *" lib/libcog.a "* ]]; then args="-DCHECK_WGPU $args"; fi
    echo "$zip: $toolchain $args"
    eval "$toolchain $args"
    count=$((count + 1))

    [[ ${RUN-} == none ]] && continue
    if [[ $args == *" -o "* ]]; then output=${args##* -o }; else output=${args##*/Fe}; fi
    rm -rf run && mkdir run
    # A dynamically linked game ships with its library beside it.
    cp "$output" lib/*.so lib/*.dylib lib/*.dll run/
    (cd run && ${RUN-} "./$output")
done < <(grep '^    ' README.md)

if ((count == 0)); then
    echo "$zip: no README line starts with $command" >&2
    exit 1
fi

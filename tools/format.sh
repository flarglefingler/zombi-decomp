#!/bin/bash
# Format the C++ and Objective-C++ sources with clang-format and the repository's .clang-format (docs/conventions.md,
# section 7). The shaders under engine/shaders are not formatted: clang-format does not know Metal.
#
#   tools/format.sh                 format the files that differ from HEAD (changed, staged or new), in place
#   tools/format.sh --all           format every source under engine/src, in place
#   tools/format.sh FILE...         format those files
#   tools/format.sh --check         list the changed files that are not formatted; exit 1 if any (for CI and regress)
#   tools/format.sh --check --all   the same over every source under engine/src
#
# Generated files carry `// clang-format off` (tools/abi_table.py writes it) and are left alone by clang-format itself.
set -euo pipefail
cd "$(dirname "$0")/.."

CF="${CLANG_FORMAT:-$(command -v clang-format || true)}"
if [ -z "$CF" ] && [ -x /opt/homebrew/bin/clang-format ]; then CF=/opt/homebrew/bin/clang-format; fi
if [ -z "$CF" ]; then echo "tools/format.sh: clang-format not found (brew install clang-format)" >&2; exit 2; fi

check=0
all=0
files=()
for arg in "$@"; do
    case "$arg" in
        --check) check=1 ;;
        --all) all=1 ;;
        -h|--help) sed -n '2,13p' "$0"; exit 0 ;;
        *) files+=("$arg") ;;
    esac
done

is_source() { case "$1" in engine/src/*.cpp|engine/src/*.h|engine/src/*.mm|engine/src/*.hpp|engine/src/*.inl) return 0 ;; *) return 1 ;; esac; }

if [ ${#files[@]} -eq 0 ]; then
    if [ $all -eq 1 ]; then
        while IFS= read -r f; do files+=("$f"); done < <(git ls-files 'engine/src/*.cpp' 'engine/src/*.h' 'engine/src/*.mm' 'engine/src/*.hpp' 'engine/src/*.inl')
    else
        while IFS= read -r f; do is_source "$f" && [ -f "$f" ] && files+=("$f"); done \
            < <({ git diff --name-only HEAD; git ls-files --others --exclude-standard; } | sort -u)
    fi
fi

if [ ${#files[@]} -eq 0 ]; then echo "tools/format.sh: nothing to do"; exit 0; fi

if [ $check -eq 1 ]; then
    report="$(printf '%s\n' "${files[@]}" | xargs -n 40 "$CF" --dry-run --Werror 2>&1 >/dev/null | grep 'should be clang-formatted' | cut -d: -f1 | sort -u || true)"
    if [ -n "$report" ]; then
        echo "$report" | sed 's/^/not formatted: /'
        echo "tools/format.sh: $(echo "$report" | wc -l | tr -d ' ') of ${#files[@]} files need formatting (run tools/format.sh)"
        exit 1
    fi
    echo "tools/format.sh: ${#files[@]} files formatted"
else
    printf '%s\n' "${files[@]}" | xargs -n 40 "$CF" -i
    echo "tools/format.sh: formatted ${#files[@]} files"
fi

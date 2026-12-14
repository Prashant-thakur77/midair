#!/usr/bin/env bash
# Syntax-check every QNX code path against the declared QNX 8.0 API (see qnx/tests/apicheck/README.md).
set -euo pipefail
cd "$(dirname "$0")/.."
INC=qnx/tests/apicheck/include
mapfile -t files < <(grep -rl --include='*.c' --include='*.h' '__QNX__' qnx | grep -v '^qnx/tests/apicheck/' | sort)
fail=0
for f in "${files[@]}"; do
  case "$f" in
    *.h) src=$(mktemp --suffix=.c); printf '#include "%s"\n' "$PWD/$f" > "$src" ;;
    *)   src="$f" ;;
  esac
  if gcc -std=c11 -fsyntax-only -Wall -Wextra -Werror -D__QNX__ -D_QNX_SOURCE -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE \
       -I"$INC" -Iqnx/common -Iqnx/detect -Iqnx -x c "$src"; then
    echo "ok   $f"
  else
    echo "FAIL $f"; fail=1
  fi
  [[ "$f" == *.h ]] && rm -f "$src"
done
echo "apicheck: ${#files[@]} files"
exit $fail

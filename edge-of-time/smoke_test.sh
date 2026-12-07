#!/usr/bin/env sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BIN_PATH="/tmp/aqv_core_smoke"

gcc -std=c11 -O2 -Wall -Wextra "$SCRIPT_DIR/aqv_core.c" -o "$BIN_PATH"

ACTUAL=$("$BIN_PATH" <<'EOF'
Q|missing_key
V|missing_key|500
A|100|src_b|price|10
A|200|src_a|price|12
V|price|50
V|price|100
V|price|150
Q|price
A|300|src_a|drift|v1
A|300|src_b|drift|v2
Q|drift
A|100|src_a|empty_field_test||bad
EOF
)

EXPECTED=$(cat <<'EOF'
MISS|Q|missing_key
MISS|V|missing_key|500
OK|ASSERTED|price|100
OK|ASSERTED|price|200
MISS|V|price|50
OK|V|price|100|src_b|10
OK|V|price|150|src_a|12
OK|Q|price|200|src_a|12
OK|ASSERTED|drift|300
OK|ASSERTED|drift|300
CONFLICT|Q|drift|300|v2
ERR|BAD_ASSERT_FORMAT
EOF
)

if [ "$ACTUAL" != "$EXPECTED" ]; then
  echo "SMOKE TEST FAILED"
  echo "--- ACTUAL ---"
  printf '%s\n' "$ACTUAL"
  echo "--- EXPECTED ---"
  printf '%s\n' "$EXPECTED"
  exit 1
fi

rm -f "$BIN_PATH"
echo "SMOKE TEST PASSED"

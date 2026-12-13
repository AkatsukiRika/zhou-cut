#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export PATH="${CARGO_HOME:-$HOME/.cargo}/bin:$PATH"
export CARGO_TARGET_DIR="$PWD/target"

case "$(uname -s)" in
    Darwin) library=libzhoucut_editor.dylib ;;
    Linux)  library=libzhoucut_editor.so ;;
    *) echo "需要 macOS 或 Linux" >&2; exit 1 ;;
esac

cargo build --locked -p zhoucut-editor -p zhoucut-bindgen
target/debug/zhoucut-bindgen generate --library "target/debug/$library" \
    --language "$1" --out-dir "$2" --no-format

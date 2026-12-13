#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export PATH="${CARGO_HOME:-$HOME/.cargo}/bin:$PATH"
export CARGO_TARGET_DIR="$PWD/target"
case "$PLATFORM_NAME" in
    iphonesimulator) target=aarch64-apple-ios-sim ;;
    iphoneos) target=aarch64-apple-ios ;;
    *) echo "不支持的平台 $PLATFORM_NAME" >&2; exit 1 ;;
esac

# 先由宿主机读取 UniFFI 元数据，再用目标 SDK 生成静态库。
unset SDKROOT
tools/generate-bindings.sh swift apps/ios/build/generated
cargo build --locked -p zhoucut-editor --target "$target"
cp "target/$target/debug/libzhoucut_editor.a" "$DERIVED_FILE_DIR/"

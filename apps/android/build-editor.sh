#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
export PATH="${CARGO_HOME:-$HOME/.cargo}/bin:$PATH"
export CARGO_TARGET_DIR="$PWD/target"
ndk="$1"
out="$2"
case "$(uname -s)" in
    Darwin) host=darwin-x86_64 ;;
    Linux)  host=linux-x86_64 ;;
esac
bin="$ndk/toolchains/llvm/prebuilt/$host/bin"

# 独立的 API 33 视频适配库，低版本仅加载原有编辑库。
mkdir -p "$out/shaders"
for stage in vert frag comp; do
    "$ndk/shader-tools/$host/glslc" -mfmt=num "crates/renderer/src/video.$stage" -o "$out/shaders/$stage.inc"
done

tools/generate-bindings.sh kotlin "$out/kotlin"
build_abi() {
    local target="$1" abi="$2" linker_var="$3"
    env "$linker_var=$bin/${target}24-clang" \
        cargo build --locked -p zhoucut-editor --target "$target"
    mkdir -p "$out/jniLibs/$abi"
    "$bin/${target}33-clang++" -std=c++17 -O2 -Wall -Werror -shared -fPIC -static-libstdc++ \
        -I"$out/shaders" apps/android/app/src/main/cpp/video.cpp -landroid -lnativewindow -Wl,--no-undefined -lvulkan -llog \
        -Wl,-z,max-page-size=16384 -o "$out/jniLibs/$abi/libzhoucut_video.so"
    cp "target/$target/debug/libzhoucut_editor.so" "$out/jniLibs/$abi/"
}
build_abi aarch64-linux-android arm64-v8a CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER
build_abi x86_64-linux-android x86_64 CARGO_TARGET_X86_64_LINUX_ANDROID_LINKER

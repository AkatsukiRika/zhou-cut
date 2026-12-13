# 验证指南

## 现在可以运行的检查

在仓库根目录执行。使用启用断言的 Python 3，避免 `-O` 或 `PYTHONOPTIMIZE` 跳过测试。FFmpeg 需包含 libx264、AAC 编码器，以及 v360、sendcmd、atempo 和 lavfi 支持。参考环境为 Python 3.9 和 FFmpeg 7.1.1。

```sh
python3 --version
ffmpeg -version
ffprobe -version
python3 docs/quickcut_reference.py
```

[脚本](quickcut_reference.py) 无需第三方 Python 包，会在临时目录中生成并清理素材。以进程退出码和断言判断成功，不能只看最后一行。出现编码器或滤镜缺失时，分别用 `ffmpeg -encoders`、`ffmpeg -filters` 和 `ffmpeg -h filter=v360` 检查当前安装。

| 检查 | 预期 |
| --- | --- |
| 平面裁切与变速 | 0.5×、1×、2× 分别为 240、120、60 帧，音轨规则见[媒体约定](media-contract.md) |
| 原声与附加保音高实验 | 440 Hz 估计偏差小于 8 Hz，合成标记及音轨时长偏差不超过 1 个 30 fps 帧。变速保音高仅供参考 |
| 固定朝向 | 0°、90°、179°、−179° 分别命中红、绿、蓝、蓝，输出 1920×1080，各 30 帧 |
| 跨接缝 | 162° 到 −162° 沿短弧移动，从 0 计数，第 6 至 23 帧中心命中蓝色，共 18 帧 |

该脚本只验证 FFmpeg 参考实现。

## M0-01 工程与绑定

本项用模拟器验证跨语言调用，无需视频、相册权限或真机。M0-03、M0-04 和 M0-05 的媒体通路与性能仍需逐机验收。以下命令从仓库根目录执行，首次构建需要联网下载依赖。

2026-12-13 复验时，用临时 Git 索引将源码检出到空目录，复用本机工具链和依赖缓存。Rust 单测 4 项、Android 16（API 36，arm64）仪器测试 1 项、iOS 27.2（iPhone 17 模拟器）XCTest 1 项全部通过。Android 调试包和 iOS 无签名设备构建成功，单独再生成的双端绑定与干净构建结果一致。未运行真机测试。

### 固定输入和预期

[编辑层](../crates/editor/src/lib.rs)导出 `map_time`，Kotlin 和 Swift 调用生成的 `mapTime`。依次传入入点 1000、出点 5000、每秒刻度数 1000、速率分子 2、分母 1 和输出时刻。返回值中的时间以约分后的 `ticks / timescale` 表示秒数。计算遵循[媒体约定](media-contract.md)，无效输入、越界或无法表示的结果返回空值。

| 输出刻度 | 预期结果 |
| ---: | --- |
| 0 | 源时间 1 秒 |
| 500 | 输出时长 2 秒，源时间 2 秒 |
| 2000 | 到达右开边界，Kotlin 返回 `null`，Swift 返回 `nil` |

### 工具与 Rust 测试

实测环境为 Apple Silicon、macOS 27.2.1、rustup 1.29.3、Rust 与 Cargo 1.95.0、UniFFI 0.31.2。安装 rustup 后由 [rust-toolchain.toml](../rust-toolchain.toml) 选择工具链，应用与[绑定生成器](../tools/bindgen/Cargo.toml)共用 [Cargo.lock](../Cargo.lock)。只构建一端时可跳过另一端的目标安装。

```sh
# 若当前 shell 尚未加载 rustup
. "$HOME/.cargo/env"
rustup target add aarch64-linux-android x86_64-linux-android
rustup target add aarch64-apple-ios-sim aarch64-apple-ios
cargo fmt --all --check
cargo test --workspace --locked
cargo clippy --workspace --locked --all-targets -- -D warnings
```

### Android

实测 JDK 17.0.15、Gradle Wrapper 8.11.1、Android Gradle Plugin 8.9.3、Kotlin 与 Compose 编译器 2.2.20、Material 3 1.4.0、JNA 5.17.0。设置 `JAVA_HOME` 和 `ANDROID_HOME`，安装 Android SDK Platform 36、Build Tools 35.0.0、NDK 27.0.12077973、Platform Tools 与 Emulator。应用最低 API 24，构建 arm64-v8a 和 x86_64。用 Android Studio 创建并启动一个 API 36 模拟器，测试时只连接目标模拟器，或用 `ANDROID_SERIAL` 指定。

```sh
apps/android/gradlew -p apps/android :app:assembleDebug
apps/android/gradlew -p apps/android :app:connectedDebugAndroidTest
```

[Gradle 任务](../apps/android/app/build.gradle.kts)在预构建时运行[脚本](../apps/android/build-editor.sh)，把 Kotlin 绑定和对应 ABI 的动态库放入 `apps/android/app/build/generated/editor/`。调试包 `apps/android/app/build/outputs/apk/debug/app-debug.apk` 使用本机调试签名。[仪器测试](../apps/android/app/src/androidTest/java/com/zhoucut/app/MappingTest.kt)实际加载打包的 Rust 库并断言上表结果。

### iOS

实测 Xcode 27.2（27B52）、Swift 6.4.2、iOS 27.2 模拟器。使用完整 Xcode 和 arm64 模拟器，应用部署目标为 iOS 16，测试目标为 iOS 17。用 `xcrun simctl list devices available` 查看已安装的模拟器，按本机名称替换示例中的 iPhone 17。

```sh
xcodebuild -project apps/ios/ZhouCut.xcodeproj -scheme ZhouCut \
  -destination 'generic/platform=iOS Simulator' -derivedDataPath artifacts/DerivedData build
xcodebuild -project apps/ios/ZhouCut.xcodeproj -scheme ZhouCut \
  -destination 'platform=iOS Simulator,name=iPhone 17' -derivedDataPath artifacts/DerivedData test
# 可选，检查设备架构的编译与链接，不安装到手机
xcodebuild -project apps/ios/ZhouCut.xcodeproj -scheme ZhouCut \
  -destination 'generic/platform=iOS' -derivedDataPath artifacts/DerivedData CODE_SIGNING_ALLOWED=NO build
```

Xcode [构建脚本](../apps/ios/build-editor.sh)生成 `apps/ios/build/generated/` 下的 Swift 文件、C 头和模块映射，按平台链接 Rust 静态库。[XCTest](../apps/ios/ZhouCutTests/MappingTests.swift)在宿主应用内验证上表结果。模拟器无需开发团队。后续真机运行时在 Xcode 的 Signing & Capabilities 选择本机 Team，签名材料留在本机。

### 单独再生成绑定

修改 Rust 接口后重新构建即可同步对应平台的绑定和库。只检查生成代码时，运行以下两条命令。它们通过[公共脚本](../tools/generate-bindings.sh)读取宿主动态库中的 UniFFI 元数据，不交叉编译移动端库。生成物均在忽略目录内，无需手改或提交。

```sh
tools/generate-bindings.sh kotlin apps/android/app/build/generated/editor/kotlin
tools/generate-bindings.sh swift apps/ios/build/generated
```

## M0-02 离屏渲染

在 Android 和 iOS 模拟器中分别调用同一个 Rust 诊断入口。两端均须实际提交 WGSL 渲染并回读纹理。没有可用的图形后端时测试失败。此项无需真机、视频或相册权限。

固定输入为一张 64×4 的 `Rgba8Unorm` 纹理。按行从左上角开始，RGB 三通道都取 `g = 64*y + x`，覆盖全范围 0–255。偶数行 Alpha 为 255，奇数行为 128，使用非预乘颜色。直接处理归一化码值，不做 sRGB 转换或视频有限范围映射。

对比度以 0.5 为中心，RGB 预期为 `round(clamp((g - 127.5) * contrast + 127.5, 0, 255))`。逐像素检查三个通道的绝对误差，Alpha 始终要求原样保留。

| 对比度 | 输入 0、64、127、128、191、255 的预期灰度 | RGB 每通道最大允许误差 |
| ---: | --- | ---: |
| 1.0 | 0、64、127、128、191、255 | 0 |
| 1.5 | 0、32、127、128、223、255 | 1 个 8 位码值 |

### 运行和判读

沿用 M0-01 的工具链和绑定生成命令。桌面测试需要 Metal 或 Vulkan。先启动支持 Vulkan 的 Android 模拟器，并按本机安装情况选择支持 Metal 的 iOS 模拟器。

```sh
cargo test -p zhoucut-renderer --locked -- --nocapture
apps/android/gradlew -p apps/android :app:connectedDebugAndroidTest
xcodebuild -project apps/ios/ZhouCut.xcodeproj -scheme ZhouCut \
  -destination 'platform=iOS Simulator,name=iPhone 17' -derivedDataPath artifacts/DerivedData test
```

[Android 仪器测试](../apps/android/app/src/androidTest/java/com/zhoucut/app/OffscreenTest.kt)和 [iOS XCTest](../apps/ios/ZhouCutTests/OffscreenTests.swift) 通过 UniFFI 调用 `probeGrayRamp`。[渲染层](../crates/renderer/src/probe.rs)上传一次合成图，用[同一着色器](../crates/renderer/src/contrast.wgsl)绘制到另一张纹理，再复制到回读缓冲。等待提交完成并成功映射后，Rust 检查整张图，释放映射和资源。每次调用只返回后端、RGB 和 Alpha 的最大绝对误差以及输入 64、191 的红通道读数。Android 用 `adb -e logcat -d -s OffscreenTest:I` 查读数，iOS 查看测试控制台。

此同步入口每次都创建设备与管线，仅用于固定图诊断。视频通路仍需验证原生缓冲导入、颜色转换、资源复用和同步，不能用这里的回读推断每帧拷贝次数或播放性能。

### 实测结果

2026-12-13 使用 wgpu 28.0.0 和 M0-01 的工具链。每个环境分别渲染两次，每次检查 256 个像素。表中采样值按输入 64、191 排列，最大误差取两次渲染中的较大值。

| 环境 | 后端 | 恒等 | 对比度 1.5 | RGB / Alpha 最大误差 |
| --- | --- | --- | --- | --- |
| Apple Silicon 桌面 | Metal | 64、191 | 32、223 | 0 / 0 |
| Android 16 模拟器（API 36，arm64） | Vulkan（SwiftShader） | 64、191 | 32、223 | 0 / 0 |
| iOS 27.2 模拟器（iPhone 17） | Metal | 64、191 | 32、223 | 0 / 0 |

Rust 工作区 6 项测试、Android 仪器测试 2 项和 iOS XCTest 2 项通过。Android 调试包与 iOS 无签名设备构建成功。未运行真机测试，SwiftShader 为软件实现。M0-03、M0-04 仍需在各自目标手机上验证。

### Android 模拟器兼容性

在 API 36 arm64 模拟器上使用 SwiftShader，恢复 wgpu 默认调试标志后运行上述仪器测试，可复测以下问题。

- 默认配置创建输入纹理时，`vulkan.ranchu.so` 在 `vk_common_SetDebugUtilsObjectNameEXT` 中空指针崩溃。
- 只设置 `DISCARD_HAL_LABELS` 后越过该处，但 SwiftShader 报告 `Invalid source language operand: 10`，渲染未返回，停止了该次测试。

Android 离屏诊断实例关闭 `InstanceFlags::DEBUG`，代价是图形调试器中缺少驱动对象名和着色器源码调试信息。保留 `VALIDATION` 的默认设置、相同的 WGSL 和原像素容差。

## 双端真机验收计划

使用 Sony Xperia 1 III 与 iPhone 16。记录当前提交、系统版本、构建类型、屏幕刷新率、供电和温度状态。两端使用相同样片，记录校验值、编码、码率、关键帧间隔和帧率。基准建议采用 H.264、8-bit BT.709 SDR、恒定帧率 MP4，带 AAC 原声。另测无声、竖屏旋转和高运动素材。

| 场景 | 操作和测量 | 建议目标 |
| --- | --- | --- |
| M0 连续播放 | 发布构建预热后，原片 1× 开调色播放 60 秒，记录应显示帧数和实际呈现的不同源帧数 | 丢帧率 ≤1%，无超过 100ms 的停顿 |
| M0 调色 | 连续拖动滑杆，记录每次输入至对应画面呈现的延迟 | P95 ≤100ms |
| M0 导出 | 完整回读成片，检查首、中、尾的方向、色彩、时间戳及闪光与声音标记 | 片长误差 ≤1 个输出帧，1× 音画偏差 ≤40ms |
| M1 定位 | 随机定位 30 次，记录松手至正确帧呈现的延迟，包含接近出点的位置 | P95 ≤250ms |
| M1 恢复 | 修改裁切与调色并提交，杀进程重启。撤销素材权限后再次打开 | 参数一致，缺失素材可重选，原片无改动 |
| M1 失败处理 | 变速后切回原速，取消一次导出，再模拟空间不足后重试 | 声音恢复，失败或取消时相册无残片，重试只生成一份成片 |
| M2 全景 | 在同一时间反复定位，检查 ±180° 接缝、两极、缩放和导出 | 无反向绕圈、翻转、黑边或随定位次数累积的旋转 |
| M3 持续负载 | 每档循环 10 分钟，单列首分钟与末分钟数据 | 分机型报告热降频、丢帧和内存变化 |

1080p30 是达标档，2.7K60 是优秀档，4K60 是卓越档。2.7K 记录实际宽高。分别报告原片、原片降渲染尺寸与代理素材，60 fps 降至 30 fps 不计入对应档通过。桌面、模拟器与真机结果分列。

## 报告模板

将原始录像、日志和追踪文件存入本地 `artifacts/`，提交报告前去除个人路径、设备序列号和私人媒体信息。未测项写明原因，不能填零。

```text
任务编号 / 提交 / 构建类型
设备 / 系统 / 测试工具版本
样片校验值 / 编码 / 分辨率 / 帧率 / 预览方式
复现命令或操作步骤
预期值 / 实测值 / 样本量
结论（通过、失败、未运行）及原因
脱敏证据位置 / 待复核风险
```

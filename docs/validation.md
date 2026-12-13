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

本项用模拟器验证跨语言调用，无需视频、相册权限或真机。媒体通路与性能的逐机验收另列。以下命令从仓库根目录执行，首次构建需要联网下载依赖。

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

[Gradle 任务](../apps/android/app/build.gradle.kts)在预构建时运行[脚本](../apps/android/build-editor.sh)，按 [UniFFI 配置](../crates/editor/uniffi.toml)生成 Android 绑定，使用带系统版本判断的对象回收逻辑。脚本把 Kotlin 绑定和对应 ABI 的动态库放入 `apps/android/app/build/generated/editor/`。调试包 `apps/android/app/build/outputs/apk/debug/app-debug.apk` 使用本机调试签名。[仪器测试](../apps/android/app/src/androidTest/java/com/zhoucut/app/MappingTest.kt)实际加载打包的 Rust 库并断言上表结果。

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

Rust 工作区 6 项测试、Android 仪器测试 2 项和 iOS XCTest 2 项通过。Android 调试包与 iOS 无签名设备构建成功。未运行真机测试，SwiftShader 为软件实现。真机结果见后续任务。

### Android 模拟器兼容性

在 API 36 arm64 模拟器上使用 SwiftShader，恢复 wgpu 默认调试标志后运行上述仪器测试，可复测以下问题。

- 默认配置创建输入纹理时，`vulkan.ranchu.so` 在 `vk_common_SetDebugUtilsObjectNameEXT` 中空指针崩溃。
- 只设置 `DISCARD_HAL_LABELS` 后越过该处，但 SwiftShader 报告 `Invalid source language operand: 10`，渲染未返回，停止了该次测试。

Android 离屏诊断实例关闭 `InstanceFlags::DEBUG`，代价是图形调试器中缺少驱动对象名和着色器源码调试信息。保留 `VALIDATION` 的默认设置、相同的 WGSL 和原像素容差。

## M0-03 Android 媒体通路

运行 `tools/m0-03-sample.sh`，保留生成的 `local-media/ZhouCut-M0.mp4` 供两机共用。基准输入为 6 秒 1920×1080、30 fps、H.264 8-bit、BT.709 SDR 有限范围、48 kHz AAC。1× 全片，对比度 1.5。预期相册新文件可解码 180 帧，PTS 单调，首尾约 0 和 5.967 秒，片长误差不超过一帧。首、中、尾画面左上和右上灰块应从约 64、191 变为 32、223（有损编解码每通道允许 ±5），中央闪光在帧 30、90、150，440 Hz 声音起点与闪光相差不超过 40 ms。无声版应省略音轨。预览应能看到同一调色效果，滑杆可调。

### 真机复测

沿用 M0-01 工具链，确保 Platform Tools 在 PATH 中。只连接目标手机，保持解锁。Android 13 起可读取 Image 的同步 fence。应用最低 API 仍为 24，旧系统保留映射示例。构建脚本使用 NDK 自带的 glslc 和 clang++ 为两种 ABI 编译独立的 Vulkan 适配库。Rust 编辑快照通过原有双端绑定脚本再生成，iOS 仅增加绑定测试。

从仓库根目录运行，已生成样片时跳过第一行。仪器测试只将指定目录的样片打包进测试 APK，完成后删除本轮测试创建的相册条目。未传 `-Pm0Media` 时跳过两项真机往返测试，不能据此认定通过。

```sh
tools/m0-03-sample.sh
mkdir -p apps/android/app/build/m0-fixture
cp local-media/ZhouCut-M0.mp4 apps/android/app/build/m0-fixture/
ffmpeg -n -i local-media/ZhouCut-M0.mp4 -c:v copy -an apps/android/app/build/m0-fixture/ZhouCut-silent.mp4
apps/android/gradlew -p apps/android -Pm0Media :app:assembleDebug :app:connectedDebugAndroidTest :app:lintDebug
adb -d logcat -d -s ZhouVideo:I OffscreenTest:I
```

再按 [README](../README.md#在-xperia-上试用) 安装调试包、推送样片、选片、拖动、导出并回放。系统文档选择器仅授权所选文件。对比度 1.50 导出后，用本次实际文件名替换下方示例。检查脚本需要开启 Python 断言。

```sh
adb -d shell ls /sdcard/Movies/ZhouCut/
mkdir -p artifacts/m0-03
adb -d pull /sdcard/Movies/ZhouCut/ZhouCut-时间戳.mp4 artifacts/m0-03/export.mp4
python3 tools/check-m0-video.py artifacts/m0-03/export.mp4
```

[真机测试](../apps/android/app/src/androidTest/java/com/zhoucut/app/VideoTest.kt)检查发布后的视频和音轨、逐帧 PTS（允许 20 μs 的时间基换算误差），并独立解码首帧读取 Y 平面。对比度 1.5 时，两灰块和红、绿块的 Y 应为 43、208、63、173，每项允许 ±4。[成片检查](../tools/check-m0-video.py)在 Mac 上独立解码，核对 180 个 PTS、视频格式、时长、RGB、闪光、声调和偏移。画面坐标依赖[固定样片](../tools/m0-03-sample.sh)。

### 帧传递与释放

- [解码](../apps/android/app/src/main/java/com/zhoucut/app/VideoSource.kt)先查询解码器和编码器的 1080p30 能力。每次只放行一帧到 PRIVATE ImageReader（最多持有 2 张），取下一张，核对 Image 纳秒时间戳等于解码 PTS 微秒值乘 1000，等待有效的生产者 fence。实测 AHardwareBuffer 为 1920×1088、stride 1920、格式 0x7fa30c06，左上可见 1920×1080。私有平面布局不可见。
- [Vulkan 适配](../apps/android/app/src/main/cpp/video.cpp)查询到 VkFormat 为 UNDEFINED、externalFormat 为 506。它需要不可变组合采样器，不能当普通 wgpu RGBA 纹理使用。逐帧导入外部内存，从 FOREIGN 队列取得所有权，按 BT.709 窄范围采样并排除底部填充。预览和导出复用 [Rust 快照求值](../crates/editor/src/video.rs)和[同一段采样与调色代码](../crates/renderer/src/video.glsl)。两条路径都在命令末尾归还队列所有权，等待提交 fence 后才销毁导入视图、图像及内存引用，再关闭 HardwareBuffer 与 Image。管线、描述符和命令池在一次播放或导出中复用。
- [预览](../apps/android/app/src/main/java/com/zhoucut/app/Preview.kt)按单调时钟和原片 PTS 调度，MediaPlayer 播放原声。直接绘制到 1920×1080 RGBA8 SurfaceView 交换链（实测 4 张），呈现等待该图像的写完信号量，重新取得交换链图像后才复用。应用层整帧拷贝 0 次，另有 1 次 GPU 绘制。滑杆在下一帧更新快照，回放成片时用恒等参数。
- [导出](../apps/android/app/src/main/java/com/zhoucut/app/VideoExport.kt)固定启动时的快照，先排空编码输出再等待输入槽。[计算着色器](../crates/renderer/src/video.comp)直接写可映射的一致性缓冲，有限范围 I420、2×2 平均色度。GPU 写入屏障及 fence 完成后，按 Y、U、V 三个平面复制一次整帧，共 3,110,400 字节，行跨度 1920、960、960。只接受紧密平面布局。以原 PTS 入队后由编码器持有，出队才能复用。全程不经 Kotlin 传像素数组。拷贝统计仅覆盖应用显式操作，驱动、合成器和编解码器内部未知。
- AAC 压缩包沿用原始时间戳，不单独归零。收到编码 EOS 后停止复用器并关闭文件，再从 MediaStore 待发布条目完整解码。核对帧数和音轨后清除 IS_PENDING。换片、停止、退后台时取消旧请求并串行回收资源，等待 GPU 完成，失败或取消时删除未发布条目。进程被强杀的恢复策略尚未验证。

### 2026-12-13 实测

基于 `5afebf7` 加本次工作区改动。Sony Xperia 1 III（Android 13，API 33，Adreno 660），Debug，屏幕模式 120 Hz，外接供电，系统热状态 0，复测时电池温度 31.9 °C。使用原分辨率合成标记片，无代理。FFmpeg 7.1.1 生成的输入视频码率约 9.84 Mb/s，关键帧间隔 30 帧，SHA-256 为 `2728295639dab068abf8c998c90094386adae99be232c28b36d41f31dac7e777`。不同编码环境可能生成不同指纹，M0-04 请直接复用该文件。

| 检查 | 结果 |
| --- | --- |
| 能力与实际运行 | c2.qti.avc.decoder 与 c2.qti.avc.encoder 均支持 1080p30。有声及无声各 180 帧，导出、发布后逐帧回读通过。无声版无音轨 |
| 界面操作 | 真机系统选片、播放中拖动、导出、回放通过。截屏左右灰块从 64、191 变为 32、223，成片回放为 33、222。预览提交 180 帧约 5.978 秒，回放提交 180 帧约 5.981 秒 |
| 相册成片 | IS_PENDING 为 0。H.264 约 14.00 Mb/s，视频时间基 1/90000，首尾解码输入 PTS 为 0、5,966,666 μs。成片 180 个显示时间戳相对 30 fps 理论值最大偏差 0.33 μs。视频 6.000 秒，AAC 与容器 6.016 秒 |
| 独立读回 | 帧 0、90、179 左右灰块 RGB 各通道均为 31、221，红绿通道最大误差 2。闪光帧 30、90、150，声音起点均晚 0.21 ms，频率 439.98–440.08 Hz |
| 回归 | 参考脚本、Rust 7 项及 fmt、Clippy 通过。Android Debug 构建、真机 5 项（0 跳过）和 lint 通过，6 条警告为工具及依赖版本提示和缺少应用图标。iOS 模拟器 3 项和无签名设备构建通过 |

**编码端取舍。** 同一输入曾用 Vulkan 直接呈现到 MediaCodec 输入 Surface。首帧指定 0 ns 时设备自动填入系统时间，只编码出 1 帧，改为 1 ns 可恢复 180 帧。即使指定 BT.709，独立解码红绿块仍读到 Y=81、145（符合 BT.601）。因此改用显式 I420 输入并直接提交微秒 PTS，红绿块恢复 63、173。代价是一次整帧拷贝和 GPU 等待，单次 180 帧编码阶段从约 1 秒增至约 2 秒。该诊断路径尚未验证其他编码器的布局。

本机证据在 `artifacts/m0-03/`，包括 `final.log`、`final-device.log`、`identity.png`、`graded150.png`、`replay.png`、`export.mp4` 和早期失败记录。仅验证 M0-03 功能。提交帧数不能代表显示帧数，发布构建预热后 60 秒丢帧率、长停顿和交互 P95、实际听感及高运动实拍留待逐机复核。未运行 iPhone 真机。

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

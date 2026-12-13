# 洲剪 ZhouCut

面向 Android 和 iOS 的移动影像编辑项目。首个目标是让用户从相册打开一段视频，边预览边裁切、调色和变速，随时恢复草稿，并把成片存回相册。

**当前处于 M0 预研阶段。** Android 已在 Xperia 1 III 上跑通 1080p30 选片、调色预览、导出和相册回读。iOS 仍显示时间映射示例。两端通过 UniFFI 调用 Rust 编辑层，测试覆盖共享编辑快照和 wgpu 离屏调色。

## 构建最小应用

按[验证指南](docs/validation.md#m0-01-工程与绑定)准备 Rust、Android SDK 和 Xcode，在仓库根目录执行。两端构建都会重新生成对应语言的绑定。

```sh
cargo test --workspace --locked
apps/android/gradlew -p apps/android :app:assembleDebug
xcodebuild -project apps/ios/ZhouCut.xcodeproj -scheme ZhouCut \
  -destination 'generic/platform=iOS Simulator' -derivedDataPath artifacts/DerivedData build
```

用 Android Studio 打开 `apps/android/`，或用 Xcode 打开 `apps/ios/ZhouCut.xcodeproj`。M0-01 时间映射由双端测试覆盖，iOS 和 Android 13 以下的界面仍显示 [1s, 5s) 的 2× 示例。

## 在 Xperia 上试用

连接一台已授权 ADB 的 Xperia 1 III，在根目录执行。首次生成样片需要 FFmpeg，已有同名样片时跳过生成。推送前确认手机 Movies 目录没有同名私人文件。

```sh
tools/m0-03-sample.sh
adb -d push local-media/ZhouCut-M0.mp4 /sdcard/Movies/
adb -d shell am broadcast -a android.intent.action.MEDIA_SCANNER_SCAN_FILE -d file:///sdcard/Movies/ZhouCut-M0.mp4
apps/android/gradlew -p apps/android :app:installDebug
adb -d shell am start -n com.zhoucut.app/.MainActivity
```

点「选片」打开样片，播放时把对比度滑到 1.50，点「导出」后等待回读完成。新文件保存在相册 `Movies/ZhouCut`，点「回放成片」查看。实验入口需要 Android 13 及以上，暂限横向无旋转的 1080p30 H.264、BT.709 有限范围 SDR，支持 AAC 或无声。见[真机测试、成片复核与硬件限制](docs/validation.md#m0-03-android-媒体通路)。

## 验证离屏渲染

M0-02 从测试入口运行。桌面需要可用的 Metal 或 Vulkan 后端。移动端使用支持 Vulkan 的 Android 模拟器和支持 Metal 的 iOS 模拟器，无需连接手机。先启动 Android 模拟器，再执行以下命令。

```sh
cargo test -p zhoucut-renderer --locked -- --nocapture
apps/android/gradlew -p apps/android :app:connectedDebugAndroidTest
xcodebuild -project apps/ios/ZhouCut.xcodeproj -scheme ZhouCut \
  -destination 'platform=iOS Simulator,name=iPhone 17' -derivedDataPath artifacts/DerivedData test
```

测试逐像素检查恒等输出和 1.5 倍对比度。输入灰度 64、191 应分别变为 32、223，详见[色彩范围、容差和实测结果](docs/validation.md#m0-02-离屏渲染)。

## 本地运行参考实验

准备 Python 3、FFmpeg 和 ffprobe。无需下载素材或连接手机。在仓库根目录运行以下命令。

```sh
python3 docs/quickcut_reference.py
```

脚本在临时目录生成测试视频，检查变速后的帧数、音轨、全景取景方向和跨接缝运镜。成功时应看到 240、120、60 帧及预期一致的蓝色标记帧序列。有关编解码器要求及真机测试方法，见[验证指南](docs/validation.md)。

## 从哪里开始

| 目标 | 入口 |
| --- | --- |
| 让 Agent 接手任务 | [AGENTS.md](AGENTS.md) |
| 选择下一项工作、判断是否完成 | [里程碑与任务清单](docs/roadmap.md) |
| 设计跨端接口、处理视频帧 | [媒体与编辑约定](docs/media-contract.md) |
| 了解产品取舍、方案和风险 | [可行性分析](docs/feasibility.md) |

首版优先做双端平面 Quick Cut，同时验证从已拼接的全景 MP4 选取视角、设置关键帧并导出平面视频。相机、图片编辑和多轨剪辑留待后续阶段。

## 许可证

[MIT](LICENSE) © 2026 AkatsukiRika

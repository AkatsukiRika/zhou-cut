import SwiftUI

private extension Time {
    var secondsLabel: String {
        timescale == 1 ? "\(ticks) 秒" : "\(ticks)/\(timescale) 秒"
    }
}

@main
struct ZhouCutApp: App {
    private let sample = mapTime(
        sourceIn: 1000, sourceOut: 5000, timescale: 1000,
        speedNum: 2, speedDen: 1, output: 500
    )

    var body: some Scene {
        WindowGroup {
            VStack(alignment: .leading, spacing: 12) {
                Text("洲剪 · 时间映射").font(.title)
                Text("原片 [1s, 5s) · 2×")
                if let sample {
                    Text("输出时长  \(sample.duration.secondsLabel)")
                    Text("输出 0.5 秒 → 原片 \(sample.source.secondsLabel)")
                } else {
                    Text("无法映射此时刻")
                }
            }
            .padding(32)
        }
    }
}

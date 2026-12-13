import XCTest
@testable import ZhouCut

final class MappingTests: XCTestCase {
    func testVideoSnapshot() {
        let frame = VideoEdit(contrast: 1.5).frame(sourcePtsUs: 33_333)
        XCTAssertEqual(frame.ptsUs, 33_333)
        XCTAssertEqual(frame.gain, 1.5)
        XCTAssertEqual(frame.bias, -0.25)
    }

    func testDoubleSpeedClip() throws {
        let sample = try XCTUnwrap(mapTime(
            sourceIn: 1000, sourceOut: 5000, timescale: 1000,
            speedNum: 2, speedDen: 1, output: 500
        ))
        XCTAssertEqual(sample.duration, Time(ticks: 2, timescale: 1))
        XCTAssertEqual(sample.source, Time(ticks: 2, timescale: 1))
        let start = mapTime(
            sourceIn: 1000, sourceOut: 5000, timescale: 1000,
            speedNum: 2, speedDen: 1, output: 0
        )
        XCTAssertEqual(start?.source, Time(ticks: 1, timescale: 1))
        XCTAssertNil(mapTime(
            sourceIn: 1000, sourceOut: 5000, timescale: 1000,
            speedNum: 2, speedDen: 1, output: 2000
        ))
    }
}

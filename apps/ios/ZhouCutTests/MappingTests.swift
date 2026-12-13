import XCTest
@testable import ZhouCut

final class MappingTests: XCTestCase {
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

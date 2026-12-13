import XCTest
@testable import ZhouCut

final class OffscreenTests: XCTestCase {
    func testGrayRamp() throws {
        try checkRamp(1.0, low: 64, high: 191, tolerance: 0)
        try checkRamp(1.5, low: 32, high: 223, tolerance: 1)
    }

    private func checkRamp(_ contrast: Float, low: Int, high: Int, tolerance: Int) throws {
        let report = try probeGrayRamp(contrast: contrast)
        print(contrast, report)
        XCTAssertEqual(report.backend, "Metal")
        XCTAssertEqual(report.maxAlphaError, 0)
        XCTAssertLessThanOrEqual(Int(report.maxRgbError), tolerance)
        XCTAssertLessThanOrEqual(abs(Int(report.gray64) - low), tolerance)
        XCTAssertLessThanOrEqual(abs(Int(report.gray191) - high), tolerance)
    }
}

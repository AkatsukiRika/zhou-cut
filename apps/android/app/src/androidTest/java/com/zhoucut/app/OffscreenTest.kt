package com.zhoucut.app

import android.util.Log
import kotlin.math.abs
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import uniffi.zhoucut_editor.probeGrayRamp

class OffscreenTest {
    @Test
    fun grayRamp() {
        checkRamp(1.0f, 64, 191, 0)
        checkRamp(1.5f, 32, 223, 1)
    }

    private fun checkRamp(contrast: Float, low: Int, high: Int, tolerance: Int) {
        val report = probeGrayRamp(contrast)
        Log.i("OffscreenTest", "$contrast $report")
        assertEquals("Vulkan", report.backend)
        assertEquals(0, report.maxAlphaError.toInt())
        assertTrue(report.toString(), report.maxRgbError.toInt() <= tolerance)
        assertTrue(report.toString(), abs(report.gray64.toInt() - low) <= tolerance)
        assertTrue(report.toString(), abs(report.gray191.toInt() - high) <= tolerance)
    }
}

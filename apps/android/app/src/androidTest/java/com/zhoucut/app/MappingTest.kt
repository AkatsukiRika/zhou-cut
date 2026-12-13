package com.zhoucut.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test
import uniffi.zhoucut_editor.Time
import uniffi.zhoucut_editor.mapTime

class MappingTest {
    @Test
    fun doubleSpeedClip() {
        val sample = requireNotNull(mapTime(1000, 5000, 1000, 2, 1, 500))
        assertEquals(Time(2, 1), sample.duration)
        assertEquals(Time(2, 1), sample.source)
        assertEquals(Time(1, 1), mapTime(1000, 5000, 1000, 2, 1, 0)?.source)
        assertNull(mapTime(1000, 5000, 1000, 2, 1, 2000))
    }
}

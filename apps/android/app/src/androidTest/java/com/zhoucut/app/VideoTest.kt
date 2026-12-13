package com.zhoucut.app

import android.content.Context
import android.media.MediaCodec
import android.media.MediaFormat
import android.net.Uri
import android.os.Build
import android.util.Log
import androidx.test.platform.app.InstrumentationRegistry
import java.io.File
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import uniffi.zhoucut_editor.VideoEdit

class VideoTest {
    @Test
    fun snapshot() {
        VideoEdit(1.5f).use {
            val frame = it.frame(33_333)
            assertEquals(33_333L, frame.ptsUs)
            assertEquals(1.5f, frame.gain)
            assertEquals(-0.25f, frame.bias)
        }
    }

    @Test
    fun mediaRoundTrip() = roundTrip("ZhouCut-M0.mp4", true)

    @Test
    fun silentRoundTrip() = roundTrip("ZhouCut-silent.mp4", false)

    private fun roundTrip(name: String, audio: Boolean) {
        val instrumentation = InstrumentationRegistry.getInstrumentation()
        val assets = instrumentation.context.assets
        assumeTrue(InstrumentationRegistry.getArguments().getString("m0Media") == "true")
        check(Build.VERSION.SDK_INT >= 33) { "需要 Android 13 或更高版本" }
        val app = instrumentation.targetContext
        val file = File(app.cacheDir, name)
        try {
            assets.open(name).use { input -> file.outputStream().use(input::copyTo) }
            val clip = app.inspect(Uri.fromFile(file))
            runBlocking {
                val uri = VideoEdit(1.5f).use { app.export(clip, it) }
                try {
                    val result = app.inspect(uri)
                    assertEquals(audio, result.audio != null)
                    checkLuma(app, result)
                    var frame = 0
                    app.decode(result) { _, pts ->
                        assertTrue("frame=$frame pts=$pts", kotlin.math.abs(pts - frame * 1_000_000L / 30) <= 20)
                        frame++
                    }
                    assertEquals(180, frame)
                } finally {
                    app.contentResolver.delete(uri, null, null)
                }
            }
        } finally {
            file.delete()
        }
    }

    // 仅测试读取独立解码后的 Y 平面。BT.709 有限范围下，纯红和纯绿应为 63、173。
    private fun checkLuma(context: Context, result: Clip) = context.extract(result.uri) { source ->
        source.selectTrack(result.video)
        val codec = MediaCodec.createDecoderByType(MediaFormat.MIMETYPE_VIDEO_AVC)
        try {
            codec.configure(result.format, null, null, 0)
            codec.start()
            val info = MediaCodec.BufferInfo()
            repeat(120) {
                feed(codec, source)
                val index = codec.dequeueOutputBuffer(info, 10_000)
                if (index < 0) return@repeat
                checkNotNull(codec.getOutputImage(index)).use { image ->
                    val y = image.planes[0]
                    fun luma(x: Int, row: Int) = y.buffer.get(row * y.rowStride + x * y.pixelStride).toInt() and 255
                    val values = listOf(luma(160, 160), luma(1760, 160), luma(280, 430), luma(450, 800))
                    Log.i(TAG, "Y=$values")
                    values.zip(listOf(43, 208, 63, 173)).forEach { (value, expected) ->
                        assertTrue("Y=$values", kotlin.math.abs(value - expected) <= 4)
                    }
                }
                codec.releaseOutputBuffer(index, false)
                return@extract
            }
            error("未取得首帧")
        } finally {
            codec.release()
        }
    }
}

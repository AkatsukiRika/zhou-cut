package com.zhoucut.app

import android.content.Context
import android.graphics.ImageFormat
import android.hardware.HardwareBuffer
import android.media.Image
import android.media.ImageReader
import android.media.MediaCodec
import android.media.MediaExtractor
import android.media.MediaFormat
import android.media.MediaFormat.*
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import android.view.Surface
import androidx.annotation.RequiresApi
import java.nio.ByteBuffer
import java.time.Duration
import java.util.concurrent.Semaphore
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import uniffi.zhoucut_editor.VideoFrame

internal const val TAG = "ZhouVideo"

@RequiresApi(33)
internal class VideoGpu(surface: Surface?) : AutoCloseable {
    companion object {
        init { System.loadLibrary("zhoucut_video") }
    }

    private external fun open(surface: Surface?): Long
    private external fun render(
        handle: Long, buffer: HardwareBuffer, gain: Float, bias: Float,
        y: ByteBuffer?, u: ByteBuffer?, v: ByteBuffer?,
    )
    private external fun destroy(handle: Long)
    private var handle = open(surface)

    fun draw(buffer: HardwareBuffer, frame: VideoFrame, output: Image? = null) {
        check(handle != 0L)
        val planes = output?.planes
        if (planes != null) {
            check(planes.size == 3 && planes.all { it.pixelStride == 1 } &&
                planes[0].rowStride == 1920 && planes[1].rowStride == 960 && planes[2].rowStride == 960
            ) { "本机编码器未提供紧密排列的 I420 缓冲" }
        }
        render(handle, buffer, frame.gain, frame.bias, planes?.get(0)?.buffer?.slice(),
            planes?.get(1)?.buffer?.slice(), planes?.get(2)?.buffer?.slice())
    }

    override fun close() {
        destroy(handle)
        handle = 0
    }
}

internal inline fun <T> Context.extract(uri: Uri, block: (MediaExtractor) -> T): T {
    val reader = MediaExtractor()
    try {
        reader.setDataSource(this, uri, null)
        return block(reader)
    } finally {
        reader.release()
    }
}

internal fun MediaExtractor.track(prefix: String): Int? = (0 until trackCount).firstOrNull {
    getTrackFormat(it).getString(MediaFormat.KEY_MIME)?.startsWith(prefix) == true
}

internal data class Clip(val uri: Uri, val video: Int, val format: MediaFormat, val audio: Int?)

@RequiresApi(33)
internal fun Context.inspect(uri: Uri): Clip = extract(uri) { source ->
    val video = requireNotNull(source.track("video/")) { "未找到视频轨道" }
    val format = source.getTrackFormat(video)
    val audio = source.track("audio/")
    require(format.getString(KEY_MIME) == MIMETYPE_VIDEO_AVC &&
        format.getInteger(KEY_WIDTH) == 1920 && format.getInteger(KEY_HEIGHT) == 1080 &&
        format.getInteger(KEY_ROTATION, 0) == 0 && format.getInteger(KEY_FRAME_RATE, 0) == 30
    ) { "本次演示仅支持无旋转的 1920×1080、30 fps H.264 视频" }
    require(format.getInteger(KEY_COLOR_STANDARD, 0) == COLOR_STANDARD_BT709 &&
        format.getInteger(KEY_COLOR_RANGE, 0) == COLOR_RANGE_LIMITED &&
        format.getInteger(KEY_COLOR_TRANSFER, 0) == COLOR_TRANSFER_SDR_VIDEO
    ) { "请选择标注 BT.709、有限范围的 SDR 视频" }
    require(audio == null || source.getTrackFormat(audio).getString(KEY_MIME) == MIMETYPE_AUDIO_AAC) {
        "本次演示仅支持 AAC 原声或无声视频"
    }
    Log.i(TAG, "input durationUs=${format.getLong(KEY_DURATION)} AAC=${audio != null}")
    Clip(uri, video, format, audio)
}

internal fun MediaCodec.checkSize() {
    val video = codecInfo.getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC).videoCapabilities
    check(video?.areSizeAndRateSupported(1920, 1080, 30.0) == true) { "$name 不支持 1080p30" }
    Log.i(TAG, "$name supports 1080p30")
}

internal fun feed(codec: MediaCodec, source: MediaExtractor): Boolean {
    val index = codec.dequeueInputBuffer(0)
    if (index < 0) return false
    val bytes = source.readSampleData(checkNotNull(codec.getInputBuffer(index)), 0)
    if (bytes < 0) {
        codec.queueInputBuffer(index, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
        return true
    }
    codec.queueInputBuffer(index, 0, bytes, source.sampleTime, 0)
    source.advance()
    return false
}

@RequiresApi(33)
internal suspend fun Context.decode(
    clip: Clip,
    consume: suspend (HardwareBuffer, Long) -> Unit,
): Int = extract(clip.uri) { source ->
    source.selectTrack(clip.video)
    val available = Semaphore(0)
    val reader = ImageReader.newInstance(
        1920, 1080, ImageFormat.PRIVATE, 2, HardwareBuffer.USAGE_GPU_SAMPLED_IMAGE,
    )
    reader.use {
        reader.setOnImageAvailableListener({ available.release() }, Handler(Looper.getMainLooper()))
        val codec = MediaCodec.createDecoderByType(MediaFormat.MIMETYPE_VIDEO_AVC)
        try {
            codec.checkSize()
            codec.configure(clip.format, reader.surface, null, 0)
            codec.start()
            val info = MediaCodec.BufferInfo()
            var submittedEos = false
            var frames = 0
            var last = -1L
            var deadline = SystemClock.elapsedRealtime() + 10_000
            while (true) {
                currentCoroutineContext().ensureActive()
                check(SystemClock.elapsedRealtime() < deadline) { "解码超时" }
                if (!submittedEos) submittedEos = feed(codec, source)
                val index = codec.dequeueOutputBuffer(info, 2000)
                if (index < 0) continue
                val pts = info.presentationTimeUs
                val visible = info.size > 0
                codec.releaseOutputBuffer(index, visible)
                if (visible) {
                    check(pts > last) { "视频时间戳异常" }
                    check(available.tryAcquire(3, TimeUnit.SECONDS)) { "等待解码帧超时" }
                    checkNotNull(reader.acquireNextImage()).use { image ->
                        image.fence.use { fence ->
                            check(!fence.isValid || fence.await(Duration.ofSeconds(2))) { "解码缓冲未就绪" }
                        }
                        if (frames == 0) Log.i(TAG, "firstUs=$pts imageNs=${image.timestamp} crop=${image.cropRect}")
                        check(image.timestamp == pts * 1000) { "图像与解码时间戳不符" }
                        check(image.cropRect.let { it.left == 0 && it.top == 0 && it.width() == 1920 && it.height() == 1080 }) {
                            "不支持此解码裁切区域"
                        }
                        checkNotNull(image.hardwareBuffer).use { consume(it, pts) }
                    }
                    last = pts
                    frames++
                    deadline = SystemClock.elapsedRealtime() + 10_000
                }
                if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) break
            }
            check(frames > 0) { "视频没有可解码画面" }
            Log.i(TAG, "decoded=$frames lastUs=$last")
            frames
        } finally {
            codec.release()
        }
    }
}

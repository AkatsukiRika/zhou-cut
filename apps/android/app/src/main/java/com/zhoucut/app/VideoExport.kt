package com.zhoucut.app

import android.content.ContentValues
import android.content.Context
import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaExtractor
import android.media.MediaFormat
import android.media.MediaFormat.*
import android.media.MediaMuxer
import android.net.Uri
import android.os.SystemClock
import android.provider.MediaStore
import android.util.Log
import androidx.annotation.RequiresApi
import java.nio.ByteBuffer
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import uniffi.zhoucut_editor.VideoEdit

@RequiresApi(33)
private fun outputFormat() = MediaFormat.createVideoFormat(MIMETYPE_VIDEO_AVC, 1920, 1080).apply {
    setInteger(KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible)
    setInteger(KEY_COLOR_STANDARD, COLOR_STANDARD_BT709)
    setInteger(KEY_COLOR_RANGE, COLOR_RANGE_LIMITED)
    setInteger(KEY_COLOR_TRANSFER, COLOR_TRANSFER_SDR_VIDEO)
    setInteger(KEY_BIT_RATE, 14_000_000)
    setInteger(KEY_FRAME_RATE, 30)
    setInteger(KEY_I_FRAME_INTERVAL, 1)
    setInteger(KEY_MAX_B_FRAMES, 0)
}

private class MovieWriter(
    private val muxer: MediaMuxer,
    private val encoder: MediaCodec,
    private val audio: MediaExtractor?,
) {
    private val audioTrack = audio?.let { muxer.addTrack(it.getTrackFormat(it.sampleTrackIndex)) }
    private val packet = ByteBuffer.allocateDirect(64 * 1024)
    private val info = MediaCodec.BufferInfo()
    private var videoTrack = -1
    private var last = -1L
    var frames = 0
        private set

    // 只搬运压缩包，不独立归零，不把 AAC 编码预卷当成正片。
    private fun copyAudio(throughUs: Long) {
        if (audio == null || audioTrack == null) return
        while (audio.sampleTrackIndex >= 0 && audio.sampleTime <= throughUs) {
            if (audio.sampleTime >= 0) {
                packet.clear()
                val bytes = audio.readSampleData(packet, 0)
                val sample = MediaCodec.BufferInfo()
                sample.set(0, bytes, audio.sampleTime, MediaCodec.BUFFER_FLAG_KEY_FRAME)
                muxer.writeSampleData(audioTrack, packet, sample)
            }
            audio.advance()
        }
    }

    suspend fun drain(final: Boolean) {
        val deadline = SystemClock.elapsedRealtime() + 10_000
        while (true) {
            currentCoroutineContext().ensureActive()
            check(SystemClock.elapsedRealtime() < deadline) { "编码器未返回结束标记" }
            val index = encoder.dequeueOutputBuffer(info, if (final) 10_000 else 0)
            when {
                index == MediaCodec.INFO_TRY_AGAIN_LATER -> if (!final) return
                index == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED -> {
                    videoTrack = muxer.addTrack(encoder.outputFormat)
                    muxer.start()
                }
                index >= 0 -> {
                    try {
                        if (info.size > 0 && info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG == 0) {
                            val pts = info.presentationTimeUs
                            if (frames < 2) Log.i(TAG, "encoder[$frames]=$pts")
                            check(pts > last) { "编码时间戳异常" }
                            copyAudio(pts)
                            muxer.writeSampleData(videoTrack, checkNotNull(encoder.getOutputBuffer(index)), info)
                            last = pts
                            frames++
                        }
                    } finally {
                        encoder.releaseOutputBuffer(index, false)
                    }
                    if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) {
                        copyAudio(Long.MAX_VALUE)
                        Log.i(TAG, "encoded=$frames lastUs=$last")
                        return
                    }
                }
            }
        }
    }
}

@RequiresApi(33)
private suspend fun Context.encode(clip: Clip, edit: VideoEdit, muxer: MediaMuxer): Int {
    val encoder = MediaCodec.createEncoderByType(MIMETYPE_VIDEO_AVC)
    try {
        encoder.checkSize()
        encoder.configure(outputFormat(), null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
        encoder.start()
        return extract(clip.uri) { source ->
            clip.audio?.let(source::selectTrack)
            val writer = MovieWriter(muxer, encoder, source.takeIf { clip.audio != null })
            suspend fun acquire(): Int {
                val deadline = SystemClock.elapsedRealtime() + 5000
                while (true) {
                    writer.drain(false)
                    val index = encoder.dequeueInputBuffer(5000)
                    if (index >= 0) return index
                    check(SystemClock.elapsedRealtime() < deadline) { "等待编码输入超时" }
                }
            }
            val count = VideoGpu(null).use { gpu ->
                decode(clip) { buffer, pts ->
                    val frame = edit.frame(pts)
                    val index = acquire()
                    val image = checkNotNull(encoder.getInputImage(index)) { "无法取得编码平面" }
                    gpu.draw(buffer, frame, image)
                    // queueInputBuffer 之后由编码器持有 Image，直到重新出队。
                    encoder.queueInputBuffer(index, 0, 1920 * 1080 * 3 / 2, frame.ptsUs, 0)
                }
            }
            encoder.queueInputBuffer(acquire(), 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM)
            writer.drain(true)
            check(count == writer.frames) { "解码 $count 帧，编码 ${writer.frames} 帧" }
            muxer.stop()
            count
        }
    } finally {
        encoder.release()
    }
}

@RequiresApi(33)
internal suspend fun Context.export(clip: Clip, edit: VideoEdit): Uri {
    val values = ContentValues().apply {
        put(MediaStore.Video.Media.DISPLAY_NAME, "ZhouCut-${System.currentTimeMillis()}.mp4")
        put(MediaStore.Video.Media.MIME_TYPE, "video/mp4")
        put(MediaStore.Video.Media.RELATIVE_PATH, "Movies/ZhouCut")
        put(MediaStore.Video.Media.IS_PENDING, 1)
    }
    val uri = checkNotNull(contentResolver.insert(MediaStore.Video.Media.EXTERNAL_CONTENT_URI, values))
    var published = false
    try {
        val frames = checkNotNull(contentResolver.openFileDescriptor(uri, "rw")).use { fd ->
            val muxer = MediaMuxer(fd.fileDescriptor, MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4)
            try {
                encode(clip, edit, muxer)
            } finally {
                muxer.release()
            }
        }
        val result = inspect(uri)
        check((result.audio == null) == (clip.audio == null)) { "回读音轨不符" }
        check(decode(result) { _, _ -> } == frames) { "回读帧数不符" }
        currentCoroutineContext().ensureActive()
        values.clear()
        values.put(MediaStore.Video.Media.IS_PENDING, 0)
        check(contentResolver.update(uri, values, null, null) == 1)
        published = true
        Log.i(TAG, "published after readback frames=$frames")
        return uri
    } finally {
        if (!published) contentResolver.delete(uri, null, null)
    }
}

package com.zhoucut.app

import android.content.Context
import android.media.MediaPlayer
import android.util.Log
import android.view.Surface
import androidx.annotation.RequiresApi
import kotlinx.coroutines.delay
import uniffi.zhoucut_editor.VideoEdit

@RequiresApi(33)
internal suspend fun Context.preview(clip: Clip, surface: Surface, contrast: () -> Float) {
    val audio = clip.audio?.let { MediaPlayer() }
    var edit: VideoEdit? = null
    var previous = Float.NaN
    var origin = 0L
    try {
        audio?.setDataSource(this, clip.uri)
        audio?.prepare()
        VideoGpu(surface).use { gpu ->
            val count = decode(clip) { buffer, pts ->
                if (origin == 0L) {
                    origin = System.nanoTime()
                    audio?.start()
                }
                val waitMs = (origin + pts * 1000 - System.nanoTime()) / 1_000_000
                if (waitMs > 0) delay(waitMs)
                val current = contrast()
                if (current != previous) {
                    edit?.close()
                    edit = VideoEdit(current)
                    previous = current
                }
                gpu.draw(buffer, checkNotNull(edit).frame(pts))
            }
            Log.i(TAG, "preview submitted=$count elapsedMs=${(System.nanoTime() - origin) / 1_000_000}")
        }
    } finally {
        edit?.close()
        audio?.release()
    }
}

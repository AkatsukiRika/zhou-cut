package com.zhoucut.app

import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.annotation.RequiresApi
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.*
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import uniffi.zhoucut_editor.VideoEdit
import uniffi.zhoucut_editor.mapTime

class MainActivity : ComponentActivity() {
    private var job: Job? = null
    private val serial = Mutex()
    private var generation = 0
    private var clip by mutableStateOf<Clip?>(null)
    private var output by mutableStateOf<Uri?>(null)
    private var surface by mutableStateOf<Surface?>(null)
    private var playing by mutableStateOf(false)
    private var exporting by mutableStateOf(false)
    private var contrast by mutableFloatStateOf(1f)
    private var status by mutableStateOf("请选择 1080p30 · H.264 · BT.709 SDR 视频")

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContent {
            MaterialTheme {
                Column(
                    modifier = Modifier.fillMaxSize().safeDrawingPadding()
                        .verticalScroll(rememberScrollState()).padding(24.dp),
                    verticalArrangement = Arrangement.spacedBy(16.dp, Alignment.CenterVertically),
                ) {
                    if (Build.VERSION.SDK_INT >= 33) {
                        VideoControls()
                    } else {
                        Text("视频实验需要 Android 13 及以上版本")
                        val sample = remember { mapTime(1000, 5000, 1000, 2, 1, 500) }
                        Text("洲剪 · 时间映射 [1s, 5s) · 2×")
                        Text("输出时长 ${sample?.duration?.ticks} 秒，输出 0.5 秒对应原片 ${sample?.source?.ticks} 秒")
                    }
                }
            }
        }
    }

    private fun stopWork() {
        generation++
        job?.cancel()
        if (playing || exporting) status = "已停止"
        playing = false
        exporting = false
    }

    override fun onStop() {
        stopWork()
        super.onStop()
    }

    private fun runMedia(save: Boolean, action: suspend () -> Unit) {
        stopWork()
        val request = generation
        exporting = save
        playing = !save
        job = lifecycleScope.launch {
            try {
                serial.withLock { action() }
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (error: Exception) {
                if (generation == request) {
                    Log.e(TAG, "media failure", error)
                    status = error.message ?: "视频处理失败"
                }
            } finally {
                if (generation == request) {
                    playing = false
                    exporting = false
                }
            }
        }
    }

    @RequiresApi(33)
    private fun play(uri: Uri, original: Boolean = true) {
        val target = surface ?: return
        runMedia(false) {
            status = if (original) "正在预览原片" else "正在回放成片"
            val source = withContext(Dispatchers.IO) { inspect(uri) }
            if (original) clip = source
            withContext(Dispatchers.IO) {
                preview(source, target) { if (original) contrast else 1f }
            }
            status = if (original) "预览结束" else "成片回放结束"
        }
    }

    @RequiresApi(33)
    private fun save(source: Clip) {
        val frozen = contrast
        runMedia(true) {
            status = "正在导出并回读…"
            val uri = withContext(Dispatchers.IO) {
                VideoEdit(frozen).use { export(source, it) }
            }
            output = uri
            status = "已保存至相册 Movies/ZhouCut，回读通过"
        }
    }

    @RequiresApi(33)
    @Composable
    private fun VideoControls() {
        var selected by remember { mutableStateOf<Uri?>(null) }
        LaunchedEffect(selected, surface) {
            val uri = selected
            if (uri != null && surface != null) {
                selected = null
                play(uri)
            }
        }
        val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
            if (uri != null) {
                clip = null
                output = null
                contrast = 1f
                selected = uri
            }
        }
        Text("洲剪", style = MaterialTheme.typography.headlineLarge)
        AndroidView(
            modifier = Modifier.fillMaxWidth().aspectRatio(16f / 9),
            factory = { context ->
                SurfaceView(context).apply {
                    holder.setFixedSize(1920, 1080)
                    holder.addCallback(object : SurfaceHolder.Callback {
                        override fun surfaceCreated(holder: SurfaceHolder) { surface = holder.surface }
                        override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) = Unit
                        override fun surfaceDestroyed(holder: SurfaceHolder) {
                            surface = null
                            if (playing) stopWork()
                        }
                    })
                }
            },
            update = { it.keepScreenOn = playing || exporting },
        )
        Text(status, style = MaterialTheme.typography.bodyMedium)
        Text("对比度   %.2f ×".format(contrast))
        Slider(
            value = contrast, onValueChange = { contrast = it },
            valueRange = 0.5f..1.5f, enabled = clip != null && !exporting,
            onValueChangeFinished = { if (!playing) clip?.let { play(it.uri) } },
        )
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(
                enabled = !exporting && surface != null,
                onClick = { stopWork(); picker.launch(arrayOf("video/mp4")) },
            ) { Text("选片") }
            OutlinedButton(
                enabled = !exporting && clip != null && surface != null,
                onClick = { if (playing) stopWork() else clip?.let { play(it.uri) } },
            ) { Text(if (playing) "停止" else "播放") }
            Button(
                enabled = clip != null && !exporting,
                onClick = { clip?.let(::save) },
            ) { Text(if (exporting) "导出中" else "导出") }
        }
        output?.let { uri ->
            TextButton(enabled = !exporting && surface != null, onClick = { play(uri, false) }) {
                Text("回放成片")
            }
        }
    }
}

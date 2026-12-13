package com.zhoucut.app

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import uniffi.zhoucut_editor.Time
import uniffi.zhoucut_editor.mapTime

private fun Time.secondsLabel() = if (timescale == 1L) "$ticks 秒" else "$ticks/$timescale 秒"

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val sample = mapTime(1000, 5000, 1000, 2, 1, 500)
        setContent {
            MaterialTheme {
                Column(
                    modifier = Modifier.fillMaxSize().padding(32.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp, Alignment.CenterVertically),
                ) {
                    Text("洲剪 · 时间映射", style = MaterialTheme.typography.headlineMedium)
                    Text("原片 [1s, 5s) · 2×")
                    if (sample == null) {
                        Text("无法映射此时刻")
                    } else {
                        Text("输出时长  ${sample.duration.secondsLabel()}")
                        Text("输出 0.5 秒 → 原片 ${sample.source.secondsLabel()}")
                    }
                }
            }
        }
    }
}

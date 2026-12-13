/// M0 的全片 1× 快照。预览可在帧间替换快照，导出一直持有启动时的实例。
#[derive(uniffi::Object)]
pub struct VideoEdit {
    contrast: f32,
}

#[derive(uniffi::Record)]
pub struct VideoFrame {
    pub pts_us: i64,
    pub gain: f32,
    pub bias: f32,
}

#[uniffi::export]
impl VideoEdit {
    #[uniffi::constructor]
    pub fn new(contrast: f32) -> Self {
        let contrast = if contrast.is_finite() {
            contrast.clamp(0.5, 1.5)
        } else {
            1.0
        };
        Self { contrast }
    }

    // 全片原速保留显示时间戳和音视频的共同时间原点。
    pub fn frame(&self, source_pts_us: i64) -> VideoFrame {
        let [gain, bias] = zhoucut_renderer::contrast_coefficients(self.contrast);
        VideoFrame {
            pts_us: source_pts_us,
            gain,
            bias,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn frozen_grade_and_source_clock() {
        let export = VideoEdit::new(1.5);
        let preview = VideoEdit::new(f32::NAN).frame(0);
        assert_eq!((preview.gain, preview.bias), (1.0, 0.0));
        let frame = export.frame(33_333);
        assert_eq!((frame.pts_us, frame.gain, frame.bias), (33_333, 1.5, -0.25));
    }
}

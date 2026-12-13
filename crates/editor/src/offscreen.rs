#[derive(uniffi::Record)]
pub struct GrayRampReport {
    pub backend: String,
    pub max_rgb_error: u8,
    pub max_alpha_error: u8,
    pub gray64: u8,
    pub gray191: u8,
}

#[derive(Debug, thiserror::Error, uniffi::Error)]
pub enum RenderError {
    #[error("灰阶图离屏渲染失败：{reason}")]
    Offscreen { reason: String },
}

/// 同步离屏诊断，仅用于固定灰阶图测试。
#[uniffi::export]
pub fn probe_gray_ramp(contrast: f32) -> Result<GrayRampReport, RenderError> {
    let report =
        zhoucut_renderer::probe_gray_ramp(contrast).map_err(|err| RenderError::Offscreen {
            reason: err.to_string(),
        })?;
    Ok(GrayRampReport {
        backend: report.backend,
        max_rgb_error: report.max_rgb_error,
        max_alpha_error: report.max_alpha_error,
        gray64: report.gray64,
        gray191: report.gray191,
    })
}

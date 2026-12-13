use std::{error::Error, sync::mpsc, time::Duration};

use super::{FORMAT, encode_contrast};

// 64 个 RGBA8 像素恰好占 256 字节，纹理回读无需行尾填充。
const SIZE: wgpu::Extent3d = wgpu::Extent3d {
    width: 64,
    height: 4,
    depth_or_array_layers: 1,
};
const LAYOUT: wgpu::TexelCopyBufferLayout = wgpu::TexelCopyBufferLayout {
    offset: 0,
    bytes_per_row: Some(SIZE.width * 4),
    rows_per_image: None,
};

#[derive(Debug)]
pub struct GrayReport {
    pub backend: String,
    pub max_rgb_error: u8,
    pub max_alpha_error: u8,
    pub gray64: u8,
    pub gray191: u8,
}

fn ramp() -> Vec<u8> {
    (0..=255u8)
        .flat_map(|g| [g, g, g, if g / 64 % 2 == 0 { 255 } else { 128 }])
        .collect()
}

/// 仅用于离屏诊断。等待 GPU 完成后在 Rust 内比对，跨端只返回统计量和两个采样点。
pub fn probe_gray_ramp(contrast: f32) -> Result<GrayReport, Box<dyn Error>> {
    if !contrast.is_finite() || contrast < 0.0 {
        return Err("对比度必须是非负有限数".into());
    }
    let mut options = wgpu::InstanceDescriptor::default();
    if cfg!(target_os = "android") {
        // API 36 模拟器在设置 Vulkan 对象名时崩溃，SwiftShader 也无法解析
        // SPIR-V 中的 WGSL 调试信息。仅关闭诊断实例的调试信息，保留校验。
        options.flags.remove(wgpu::InstanceFlags::DEBUG);
    }
    let instance = wgpu::Instance::new(&options);
    let adapter = pollster::block_on(instance.request_adapter(&Default::default()))?;
    let (device, queue) = pollster::block_on(adapter.request_device(&wgpu::DeviceDescriptor {
        required_limits: wgpu::Limits::downlevel_defaults(),
        ..Default::default()
    }))?;

    let texture = |label, usage| {
        device.create_texture(&wgpu::TextureDescriptor {
            label: Some(label),
            size: SIZE,
            mip_level_count: 1,
            sample_count: 1,
            dimension: wgpu::TextureDimension::D2,
            format: FORMAT,
            usage,
            view_formats: &[],
        })
    };
    use wgpu::TextureUsages as Usage;
    let input = ramp();
    let source = texture("gray ramp", Usage::TEXTURE_BINDING | Usage::COPY_DST);
    let target = texture("output", Usage::RENDER_ATTACHMENT | Usage::COPY_SRC);
    queue.write_texture(source.as_image_copy(), &input, LAYOUT, SIZE);

    let readback = device.create_buffer(&wgpu::BufferDescriptor {
        label: Some("readback"),
        size: input.len() as u64,
        usage: wgpu::BufferUsages::COPY_DST | wgpu::BufferUsages::MAP_READ,
        mapped_at_creation: false,
    });
    let mut encoder = device.create_command_encoder(&Default::default());
    encode_contrast(
        &device,
        &mut encoder,
        &source.create_view(&Default::default()),
        &target.create_view(&Default::default()),
        contrast,
    );
    encoder.copy_texture_to_buffer(
        target.as_image_copy(),
        wgpu::TexelCopyBufferInfo {
            buffer: &readback,
            layout: LAYOUT,
        },
        SIZE,
    );
    let submission = queue.submit([encoder.finish()]);
    let (tx, rx) = mpsc::channel();
    readback.map_async(wgpu::MapMode::Read, .., move |result| {
        let _ = tx.send(result);
    });
    device.poll(wgpu::PollType::Wait {
        submission_index: Some(submission),
        timeout: Some(Duration::from_secs(10)),
    })?;
    rx.try_recv()??;

    let output = readback.slice(..).get_mapped_range();
    let mut report = GrayReport {
        backend: format!("{:?}", adapter.get_info().backend),
        max_rgb_error: 0,
        max_alpha_error: 0,
        gray64: output[64 * 4],
        gray191: output[191 * 4],
    };
    for (src, dst) in input.chunks_exact(4).zip(output.chunks_exact(4)) {
        let expected = ((f64::from(src[0]) - 127.5) * f64::from(contrast) + 127.5)
            .clamp(0.0, 255.0)
            .round() as u8;
        for channel in &dst[..3] {
            report.max_rgb_error = report.max_rgb_error.max(channel.abs_diff(expected));
        }
        report.max_alpha_error = report.max_alpha_error.max(dst[3].abs_diff(src[3]));
    }
    drop(output);
    readback.unmap();
    Ok(report)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn offscreen_gray_ramp() {
        for (contrast, low, high, tolerance) in [(1.0, 64, 191, 0), (1.5, 32, 223, 1)] {
            let report = probe_gray_ramp(contrast).unwrap();
            println!("{contrast}: {report:?}");
            assert!(report.max_rgb_error <= tolerance);
            assert_eq!(report.max_alpha_error, 0);
            assert!(report.gray64.abs_diff(low) <= tolerance);
            assert!(report.gray191.abs_diff(high) <= tolerance);
        }
    }

    #[test]
    fn invalid_contrast() {
        for contrast in [-1.0, f32::INFINITY, f32::NAN] {
            assert!(probe_gray_ramp(contrast).is_err());
        }
    }
}

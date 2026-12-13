uniffi::setup_scaffolding!();

mod offscreen;
mod video;
pub use offscreen::{GrayRampReport, RenderError, probe_gray_ramp};
pub use video::{VideoEdit, VideoFrame};

/// 精确秒数为 ticks / timescale，约分后跨语言传递。
#[derive(Debug, PartialEq, uniffi::Record)]
pub struct Time {
    pub ticks: i64,
    pub timescale: i64,
}

impl Time {
    fn reduced(ticks: i128, timescale: i128) -> Option<Self> {
        let (mut a, mut b) = (ticks, timescale);
        while b != 0 {
            (a, b) = (b, a % b);
        }
        Some(Self {
            ticks: (ticks / a).try_into().ok()?,
            timescale: (timescale / a).try_into().ok()?,
        })
    }
}

#[derive(Debug, uniffi::Record)]
pub struct Mapping {
    pub duration: Time,
    pub source: Time,
}

/// 入点、出点、输出时刻共用每秒 timescale 个刻度。
/// 无效区间、速率、越界时刻或无法用 i64 表示的结果返回空值。
#[uniffi::export]
pub fn map_time(
    source_in: i64,
    source_out: i64,
    timescale: i32,
    speed_num: i32,
    speed_den: i32,
    output: i64,
) -> Option<Mapping> {
    if source_in < 0
        || source_out <= source_in
        || timescale <= 0
        || speed_num <= 0
        || speed_den <= 0
        || output < 0
    {
        return None;
    }

    // 64 位时间乘 32 位速率，先交叉相乘检查右开边界，避免整除丢掉最后一个采样点。
    let (num, den, scale) = (
        i128::from(speed_num),
        i128::from(speed_den),
        i128::from(timescale),
    );
    let span = i128::from(source_out - source_in) * den;
    let offset = i128::from(output) * num;
    if offset >= span {
        return None;
    }
    Some(Mapping {
        duration: Time::reduced(span, scale * num)?,
        source: Time::reduced(i128::from(source_in) * den + offset, scale * den)?,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn double_speed_clip() {
        let sample = map_time(1000, 5000, 1000, 2, 1, 500).unwrap();
        assert_eq!(
            sample.duration,
            Time {
                ticks: 2,
                timescale: 1
            }
        );
        assert_eq!(
            sample.source,
            Time {
                ticks: 2,
                timescale: 1
            }
        );
        assert_eq!(map_time(1000, 5000, 1000, 2, 1, 0).unwrap().source.ticks, 1);
        assert!(map_time(1000, 5000, 1000, 2, 1, 1999).is_some());
        assert!(map_time(1000, 5000, 1000, 2, 1, 2000).is_none());
    }

    #[test]
    fn rational_speed_and_fractional_end() {
        let slow = map_time(30, 150, 30, 1, 2, 15).unwrap();
        assert_eq!(
            slow.source,
            Time {
                ticks: 5,
                timescale: 4
            }
        );
        assert_eq!(
            slow.duration,
            Time {
                ticks: 8,
                timescale: 1
            }
        );
        let last = map_time(0, 5, 1, 2, 1, 2).unwrap();
        assert_eq!(
            last.duration,
            Time {
                ticks: 5,
                timescale: 2
            }
        );
        assert!(map_time(0, 5, 1, 2, 1, 3).is_none());
    }

    #[test]
    fn rejects_invalid_inputs() {
        for (start, end, scale, num, den, output) in [
            (1, 1, 1, 1, 1, 0),
            (2, 1, 1, 1, 1, 0),
            (0, 1, 0, 1, 1, 0),
            (0, 1, 1, 0, 1, 0),
            (0, 1, 1, 1, -1, 0),
            (0, 1, 1, 1, 1, -1),
        ] {
            assert!(map_time(start, end, scale, num, den, output).is_none());
        }
    }

    #[test]
    fn reduces_before_narrowing() {
        let max = i64::MAX;
        let sample = map_time(0, max, 1, 2, 2, max - 1).unwrap();
        assert_eq!(sample.source.ticks, max - 1);
        assert!(map_time(0, max, 1, 1, 2, 0).is_none());
    }
}

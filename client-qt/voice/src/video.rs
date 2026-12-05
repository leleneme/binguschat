// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2026 leleneme

use std::ffi::{CString, c_char, c_int, c_void};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, LazyLock, Mutex, PoisonError, RwLock, TryLockError};
use std::time::Instant;

use futures_util::StreamExt;
use livekit::prelude::RemoteVideoTrack;
use livekit::webrtc::video_frame::native::VideoFrameBufferExt;
use livekit::webrtc::video_frame::{BoxVideoBuffer, I420Buffer, VideoBuffer, VideoBufferType, VideoFrame, VideoRotation};
use livekit::webrtc::video_source::native::NativeVideoSource;
use livekit::webrtc::video_stream::native::NativeVideoStream;
use tokio::task::AbortHandle;

use crate::engine::Shared;
use crate::event::{Emitter, Event, Source, TrackInfo};

pub const DEFAULT_WIDTH: u32 = 1280;
pub const DEFAULT_HEIGHT: u32 = 720;
pub const DEFAULT_FPS: u32 = 30;

const MAX_DIMENSION: u32 = 16384;
const MAX_FPS: u32 = 120;
const FILTER_BOX: c_int = 3;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct CameraOptions {
    pub width: u32,
    pub height: u32,
    pub fps: u32,
}

impl CameraOptions {
    pub fn from_c(width: u32, height: u32, fps: u32) -> Option<Self> {
        let options = Self {
            width: if width == 0 { DEFAULT_WIDTH } else { width },
            height: if height == 0 { DEFAULT_HEIGHT } else { height },
            fps: if fps == 0 { DEFAULT_FPS } else { fps },
        };

        let valid = options.width <= MAX_DIMENSION && options.height <= MAX_DIMENSION && options.fps <= MAX_FPS;
        valid.then_some(options)
    }
}

impl Default for CameraOptions {
    fn default() -> Self {
        Self { width: DEFAULT_WIDTH, height: DEFAULT_HEIGHT, fps: DEFAULT_FPS }
    }
}

pub const DEFAULT_SCREEN_KBPS: u32 = 5000;
const MAX_KBPS: u32 = 100_000;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ScreenOptions {
    /// None sends the screen at its own size.
    pub max_height: Option<u32>,
    pub fps: u32,
    pub kbps: u32,
    /// Keeps the frame rate rather than the sharpness when the encoder or the network cannot keep up.
    pub motion: bool,
}

impl ScreenOptions {
    pub fn from_c(max_height: u32, fps: u32, kbps: u32, motion: bool) -> Option<Self> {
        let options = Self {
            max_height: (max_height != 0).then_some(max_height),
            fps: if fps == 0 { DEFAULT_FPS } else { fps },
            kbps: if kbps == 0 { DEFAULT_SCREEN_KBPS } else { kbps },
            motion,
        };

        let valid = options.max_height.is_none_or(|height| height <= MAX_DIMENSION) && options.fps <= MAX_FPS && options.kbps <= MAX_KBPS;
        valid.then_some(options)
    }
}

/// What a published track is wished to be: its options, which differ by source.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum LocalOptions {
    Camera(CameraOptions),
    Screen(ScreenOptions),
}

impl LocalOptions {
    /// The box frames are shrunk to fit.
    pub fn bounds(&self) -> (u32, u32) {
        match self {
            Self::Camera(options) => (options.width, options.height),
            Self::Screen(options) => (MAX_DIMENSION, options.max_height.unwrap_or(MAX_DIMENSION)),
        }
    }

    pub fn source(&self) -> Source {
        match self {
            Self::Camera(_) => Source::Camera,
            Self::Screen(_) => Source::Screen,
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PixelFormat {
    I420,
    Nv12,
    Yuy2,
    Uyvy,
    Bgra,
    Rgba,
}

impl PixelFormat {
    pub fn from_c(value: c_int) -> Option<Self> {
        match value {
            1 => Some(Self::I420),
            2 => Some(Self::Nv12),
            3 => Some(Self::Yuy2),
            4 => Some(Self::Uyvy),
            5 => Some(Self::Bgra),
            6 => Some(Self::Rgba),
            _ => None,
        }
    }

    fn plane_count(self) -> usize {
        match self {
            Self::I420 => 3,
            Self::Nv12 => 2,
            _ => 1,
        }
    }

    /// Bytes one row of a plane needs.
    fn row_bytes(self, plane: usize, width: u32) -> u32 {
        let chroma = width.div_ceil(2);

        match (self, plane) {
            (Self::I420, 0) => width,
            (Self::I420, _) => chroma,
            (Self::Nv12, 0) => width,
            (Self::Nv12, _) => chroma * 2,
            (Self::Yuy2 | Self::Uyvy, _) => chroma * 4,
            (Self::Bgra | Self::Rgba, _) => width * 4,
        }
    }
}

/// A captured frame by reference: its planes belong to the caller and are only read during the call.
pub struct FrameInput {
    pub format: PixelFormat,
    pub width: u32,
    pub height: u32,
    pub planes: [*const u8; 3],
    pub strides: [i32; 3],
    pub rotation: i32,
    pub timestamp_us: i64,
}

impl FrameInput {
    fn valid(&self) -> bool {
        if self.width == 0 || self.height == 0 || self.width > MAX_DIMENSION || self.height > MAX_DIMENSION {
            return false;
        }

        (0..self.format.plane_count()).all(|plane| {
            let stride = self.strides[plane];

            !self.planes[plane].is_null()
                && stride > 0
                && u32::try_from(stride).is_ok_and(|stride| stride >= self.format.row_bytes(plane, self.width))
        })
    }
}

unsafe extern "C" {
    fn I420Copy(
        src_y: *const u8,
        src_stride_y: c_int,
        src_u: *const u8,
        src_stride_u: c_int,
        src_v: *const u8,
        src_stride_v: c_int,
        dst_y: *mut u8,
        dst_stride_y: c_int,
        dst_u: *mut u8,
        dst_stride_u: c_int,
        dst_v: *mut u8,
        dst_stride_v: c_int,
        width: c_int,
        height: c_int,
    ) -> c_int;

    fn NV12ToI420(
        src_y: *const u8,
        src_stride_y: c_int,
        src_uv: *const u8,
        src_stride_uv: c_int,
        dst_y: *mut u8,
        dst_stride_y: c_int,
        dst_u: *mut u8,
        dst_stride_u: c_int,
        dst_v: *mut u8,
        dst_stride_v: c_int,
        width: c_int,
        height: c_int,
    ) -> c_int;

    fn YUY2ToI420(
        src: *const u8,
        src_stride: c_int,
        dst_y: *mut u8,
        dst_stride_y: c_int,
        dst_u: *mut u8,
        dst_stride_u: c_int,
        dst_v: *mut u8,
        dst_stride_v: c_int,
        width: c_int,
        height: c_int,
    ) -> c_int;

    fn UYVYToI420(
        src: *const u8,
        src_stride: c_int,
        dst_y: *mut u8,
        dst_stride_y: c_int,
        dst_u: *mut u8,
        dst_stride_u: c_int,
        dst_v: *mut u8,
        dst_stride_v: c_int,
        width: c_int,
        height: c_int,
    ) -> c_int;

    // libyuv's ARGB is B, G, R, A in memory; its ABGR is R, G, B, A.
    fn ARGBToI420(
        src: *const u8,
        src_stride: c_int,
        dst_y: *mut u8,
        dst_stride_y: c_int,
        dst_u: *mut u8,
        dst_stride_u: c_int,
        dst_v: *mut u8,
        dst_stride_v: c_int,
        width: c_int,
        height: c_int,
    ) -> c_int;

    fn ABGRToI420(
        src: *const u8,
        src_stride: c_int,
        dst_y: *mut u8,
        dst_stride_y: c_int,
        dst_u: *mut u8,
        dst_stride_u: c_int,
        dst_v: *mut u8,
        dst_stride_v: c_int,
        width: c_int,
        height: c_int,
    ) -> c_int;

    fn I420Scale(
        src_y: *const u8,
        src_stride_y: c_int,
        src_u: *const u8,
        src_stride_u: c_int,
        src_v: *const u8,
        src_stride_v: c_int,
        src_width: c_int,
        src_height: c_int,
        dst_y: *mut u8,
        dst_stride_y: c_int,
        dst_u: *mut u8,
        dst_stride_u: c_int,
        dst_v: *mut u8,
        dst_stride_v: c_int,
        dst_width: c_int,
        dst_height: c_int,
        filtering: c_int,
    ) -> c_int;
}

/// Writable I420 planes, as raw pointers for libyuv.
struct Planes {
    y: *mut u8,
    u: *mut u8,
    v: *mut u8,
    stride_y: i32,
    stride_u: i32,
    stride_v: i32,
}

impl Planes {
    fn of(buffer: &mut I420Buffer) -> Self {
        let (stride_y, stride_u, stride_v) = buffer.strides();
        let (y, u, v) = buffer.data_mut();

        Self {
            y: y.as_mut_ptr(),
            u: u.as_mut_ptr(),
            v: v.as_mut_ptr(),
            stride_y: stride_y as i32,
            stride_u: stride_u as i32,
            stride_v: stride_v as i32,
        }
    }

    fn of_scratch(scratch: &mut [u8], width: u32, height: u32) -> Self {
        let (stride_y, stride_c) = scratch_strides(width);
        let luma = (stride_y * height) as usize;
        let chroma = (stride_c * height.div_ceil(2)) as usize;

        let (y, rest) = scratch.split_at_mut(luma);
        let (u, v) = rest.split_at_mut(chroma);

        Self {
            y: y.as_mut_ptr(),
            u: u.as_mut_ptr(),
            v: v.as_mut_ptr(),
            stride_y: stride_y as i32,
            stride_u: stride_c as i32,
            stride_v: stride_c as i32,
        }
    }
}

fn scratch_strides(width: u32) -> (u32, u32) {
    (width, width.div_ceil(2))
}

fn scratch_len(width: u32, height: u32) -> usize {
    let (stride_y, stride_c) = scratch_strides(width);
    (stride_y * height + 2 * stride_c * height.div_ceil(2)) as usize
}

/// Converts the frame to I420 into `dst`, which has the frame's size.
fn convert(input: &FrameInput, dst: &Planes) -> bool {
    let width = input.width as c_int;
    let height = input.height as c_int;
    let [p0, p1, p2] = input.planes;
    let [s0, s1, s2] = input.strides;

    // SAFETY: the caller promises each plane holds `stride` bytes for every row, and `dst` was sized
    // for this width and height.
    let status = unsafe {
        match input.format {
            PixelFormat::I420 => I420Copy(
                p0, s0, p1, s1, p2, s2, dst.y, dst.stride_y, dst.u, dst.stride_u, dst.v, dst.stride_v, width, height,
            ),
            PixelFormat::Nv12 => {
                NV12ToI420(p0, s0, p1, s1, dst.y, dst.stride_y, dst.u, dst.stride_u, dst.v, dst.stride_v, width, height)
            }
            PixelFormat::Yuy2 => {
                YUY2ToI420(p0, s0, dst.y, dst.stride_y, dst.u, dst.stride_u, dst.v, dst.stride_v, width, height)
            }
            PixelFormat::Uyvy => {
                UYVYToI420(p0, s0, dst.y, dst.stride_y, dst.u, dst.stride_u, dst.v, dst.stride_v, width, height)
            }
            PixelFormat::Bgra => {
                ARGBToI420(p0, s0, dst.y, dst.stride_y, dst.u, dst.stride_u, dst.v, dst.stride_v, width, height)
            }
            PixelFormat::Rgba => {
                ABGRToI420(p0, s0, dst.y, dst.stride_y, dst.u, dst.stride_u, dst.v, dst.stride_v, width, height)
            }
        }
    };

    status == 0
}

fn scale(src: [*const u8; 3], strides: [i32; 3], size: (u32, u32), dst: &Planes, target: (u32, u32)) -> bool {
    // SAFETY: the source planes hold `size` and `dst` holds `target`.
    let status = unsafe {
        I420Scale(
            src[0],
            strides[0],
            src[1],
            strides[1],
            src[2],
            strides[2],
            size.0 as c_int,
            size.1 as c_int,
            dst.y,
            dst.stride_y,
            dst.u,
            dst.stride_u,
            dst.v,
            dst.stride_v,
            target.0 as c_int,
            target.1 as c_int,
            FILTER_BOX,
        )
    };

    status == 0
}

fn rotation_of(degrees: i32) -> Option<VideoRotation> {
    match degrees {
        0 => Some(VideoRotation::VideoRotation0),
        90 => Some(VideoRotation::VideoRotation90),
        180 => Some(VideoRotation::VideoRotation180),
        270 => Some(VideoRotation::VideoRotation270),
        _ => None,
    }
}

fn degrees_of(rotation: VideoRotation) -> i32 {
    match rotation {
        VideoRotation::VideoRotation0 => 0,
        VideoRotation::VideoRotation90 => 90,
        VideoRotation::VideoRotation180 => 180,
        VideoRotation::VideoRotation270 => 270,
    }
}

fn pack(width: u32, height: u32) -> u64 {
    (u64::from(width) << 32) | u64::from(height)
}

/// A camera's or screen's frame source: converts what the capture hands over and feeds the published track.
pub struct LocalVideo {
    source: NativeVideoSource,
    kind: Source,
    bounds: (u32, u32),
    identity: String,
    emitter: Emitter,
    alive: AtomicBool,
    last_size: AtomicU64,
    scratch: Mutex<Vec<u8>>,
}

impl LocalVideo {
    pub fn new(source: NativeVideoSource, options: &LocalOptions, identity: String, emitter: Emitter) -> Self {
        Self {
            source,
            kind: options.source(),
            bounds: options.bounds(),
            identity,
            emitter,
            alive: AtomicBool::new(true),
            last_size: AtomicU64::new(0),
            scratch: Mutex::new(Vec::new()),
        }
    }

    pub fn retire(&self) {
        self.alive.store(false, Ordering::Release);
    }

    /// The size to send: the frame's, shrunk to fit the largest layer once turned upright. Never enlarged.
    fn target_size(&self, input: &FrameInput) -> (u32, u32) {
        let turned = input.rotation == 90 || input.rotation == 270;
        let (width, height) = if turned { (input.height, input.width) } else { (input.width, input.height) };

        let (max_width, max_height) = self.bounds;

        // Even, since encoders work on pairs of pixels.
        let (width, height) = if width <= max_width && height <= max_height {
            (width, height)
        } else if u64::from(width) * u64::from(max_height) > u64::from(height) * u64::from(max_width) {
            let scaled = (u64::from(height) * u64::from(max_width)).div_ceil(u64::from(width)).max(2);
            (max_width & !1, scaled as u32 & !1)
        } else {
            let scaled = (u64::from(width) * u64::from(max_height)).div_ceil(u64::from(height)).max(2);
            (scaled as u32 & !1, max_height & !1)
        };

        if turned { (height, width) } else { (width, height) }
    }

    /// False when the frame was not taken.
    pub fn push(&self, input: &FrameInput) -> bool {
        if !self.alive.load(Ordering::Acquire) || !input.valid() {
            return false;
        }

        let Some(rotation) = rotation_of(input.rotation) else { return false };

        let target = self.target_size(input);
        let mut buffer = I420Buffer::new(target.0, target.1);
        let dst = Planes::of(&mut buffer);

        let converted = if target == (input.width, input.height) {
            convert(input, &dst)
        } else if input.format == PixelFormat::I420 {
            scale(input.planes, input.strides, (input.width, input.height), &dst, target)
        } else {
            self.convert_scaled(input, &dst, target)
        };

        if !converted {
            return false;
        }

        self.report_size(target, input.rotation);

        let timestamp_us = if input.timestamp_us == 0 { now_us() } else { input.timestamp_us };
        let frame = VideoFrame { rotation, timestamp_us, frame_metadata: None, buffer };
        self.source.capture_frame(&frame);

        true
    }

    /// Converts at the frame's size into a scratch area that is kept between frames, then scales.
    fn convert_scaled(&self, input: &FrameInput, dst: &Planes, target: (u32, u32)) -> bool {
        let mut local = Vec::new();

        // Pushes can overlap: one that finds the scratch busy uses its own instead of waiting.
        let mut guard = match self.scratch.try_lock() {
            Ok(guard) => Some(guard),
            Err(TryLockError::Poisoned(poisoned)) => Some(poisoned.into_inner()),
            Err(TryLockError::WouldBlock) => None,
        };

        let scratch: &mut Vec<u8> = match guard.as_mut() {
            Some(guard) => guard,
            None => &mut local,
        };

        let needed = scratch_len(input.width, input.height);
        if scratch.len() < needed {
            scratch.resize(needed, 0);
        }

        let planes = Planes::of_scratch(scratch, input.width, input.height);

        if !convert(input, &planes) {
            return false;
        }

        let src = [planes.y as *const u8, planes.u as *const u8, planes.v as *const u8];
        let strides = [planes.stride_y, planes.stride_u, planes.stride_v];

        scale(src, strides, (input.width, input.height), dst, target)
    }

    fn report_size(&self, target: (u32, u32), rotation: i32) {
        let (width, height) = if rotation == 90 || rotation == 270 { (target.1, target.0) } else { target };

        if self.last_size.swap(pack(width, height), Ordering::Relaxed) != pack(width, height) {
            self.emitter.emit(Event::TrackResized(TrackInfo {
                identity: self.identity.clone(),
                source: self.kind,
                muted: false,
                width,
                height,
            }));
        }
    }
}

/// A decoded frame handed to the caller of the video callback.
pub struct ReceivedFrame {
    buffer: BoxVideoBuffer,
    rotation: i32,
    timestamp_us: i64,
}

#[repr(C)]
pub struct I420View {
    pub y: *const u8,
    pub u: *const u8,
    pub v: *const u8,
    pub stride_y: i32,
    pub stride_u: i32,
    pub stride_v: i32,
    pub width: u32,
    pub height: u32,
    pub rotation: i32,
    pub timestamp_us: i64,
}

impl ReceivedFrame {
    pub fn empty_view() -> I420View {
        I420View {
            y: std::ptr::null(),
            u: std::ptr::null(),
            v: std::ptr::null(),
            stride_y: 0,
            stride_u: 0,
            stride_v: 0,
            width: 0,
            height: 0,
            rotation: 0,
            timestamp_us: 0,
        }
    }

    pub fn view(&self) -> I420View {
        let empty = I420View { rotation: self.rotation, timestamp_us: self.timestamp_us, ..Self::empty_view() };

        let Some(i420) = self.buffer.as_i420() else { return empty };

        let (stride_y, stride_u, stride_v) = i420.strides();
        let (y, u, v) = i420.data();

        I420View {
            y: y.as_ptr(),
            u: u.as_ptr(),
            v: v.as_ptr(),
            stride_y: stride_y as i32,
            stride_u: stride_u as i32,
            stride_v: stride_v as i32,
            width: i420.width(),
            height: i420.height(),
            ..empty
        }
    }
}

/// The decoded buffer as it is when it already is I420, converted otherwise.
fn into_i420(buffer: BoxVideoBuffer) -> Option<BoxVideoBuffer> {
    let converted = match buffer.buffer_type() {
        VideoBufferType::I420 => return Some(buffer),
        VideoBufferType::NV12 => buffer.as_nv12()?.to_i420(),
        VideoBufferType::I420A => buffer.as_i420a()?.to_i420(),
        VideoBufferType::I422 => buffer.as_i422()?.to_i420(),
        VideoBufferType::I444 => buffer.as_i444()?.to_i420(),
        VideoBufferType::I010 => buffer.as_i010()?.to_i420(),
        VideoBufferType::Native => buffer.as_native()?.to_i420(),
        _ => return None,
    };

    Some(Box::new(converted))
}

pub type VideoCallback = extern "C" fn(user: *mut c_void, identity: *const c_char, source: c_int, frame: *mut ReceivedFrame);

/// Where decoded frames go. Callbacks run under a shared lock that closing takes exclusively, so
/// none is running, and none starts, once `close` returns.
pub struct VideoSink {
    callback: Option<VideoCallback>,
    user: *mut c_void,
    closed: RwLock<bool>,
}

// The caller guarantees `user` may be used from any thread, as documented in the header.
unsafe impl Send for VideoSink {}
unsafe impl Sync for VideoSink {}

impl VideoSink {
    pub fn new(callback: Option<VideoCallback>, user: *mut c_void) -> Self {
        Self { callback, user, closed: RwLock::new(false) }
    }

    pub fn is_connected(&self) -> bool {
        self.callback.is_some()
    }

    fn deliver(&self, identity: &CString, source: Source, frame: ReceivedFrame) {
        let closed = self.closed.read().unwrap_or_else(PoisonError::into_inner);

        if *closed {
            return;
        }

        if let Some(callback) = self.callback {
            callback(self.user, identity.as_ptr(), source.to_c(), Box::into_raw(Box::new(frame)));
        }
    }

    pub fn close(&self) {
        *self.closed.write().unwrap_or_else(PoisonError::into_inner) = true;
    }
}

/// Reads a subscribed track until it ends or the task is aborted, handing each frame to the sink.
pub fn spawn_stream(shared: Arc<Shared>, identity: String, source: Source, track: RemoteVideoTrack) -> AbortHandle {
    let task = tokio::spawn(async move {
        let Ok(name) = CString::new(identity.replace('\0', "")) else { return };

        // Only the newest frame matters: the stream keeps one and replaces it while the consumer is busy.
        let mut stream = NativeVideoStream::new(track.rtc_track());
        let mut last_size = 0;

        while let Some(frame) = stream.next().await {
            let (mut width, mut height) = (frame.buffer.width(), frame.buffer.height());

            if matches!(frame.rotation, VideoRotation::VideoRotation90 | VideoRotation::VideoRotation270) {
                std::mem::swap(&mut width, &mut height);
            }

            // A sender that stops its camera ends with a tiny black frame.
            if width <= 2 || height <= 2 {
                continue;
            }

            let rotation = degrees_of(frame.rotation);
            let timestamp_us = frame.timestamp_us;

            let Some(buffer) = into_i420(frame.buffer) else { continue };

            if pack(width, height) != last_size {
                last_size = pack(width, height);

                shared.emitter.emit(Event::TrackResized(TrackInfo { identity: identity.clone(), source, muted: false, width, height }));
            }

            shared.video.deliver(&name, source, ReceivedFrame { buffer, rotation, timestamp_us });
        }
    });

    task.abort_handle()
}

/// Microseconds on a monotonic clock, for frames pushed without a capture time. libwebrtc aligns
/// capture times to its own clock, so only the steps between frames matter.
fn now_us() -> i64 {
    static START: LazyLock<Instant> = LazyLock::new(Instant::now);
    i64::try_from(START.elapsed().as_micros()).unwrap_or(i64::MAX).max(1)
}

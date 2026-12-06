#!/usr/bin/env python3
"""Bounded scalar-only camera diagnostic; dry plan unless --capture is explicit.

Never publishes presence/health, controls backlight, opens video0, records/displays
images, or tunes a production threshold. Actual capture is a user-watched operation.
GStreamer GI is imported only in capture(), not by the pure layout/score tests.
"""
import argparse
import hashlib
import json
import math
import signal
import statistics
import time


def sample_grid(data, fmt, width, height, stride, offset=0, gx=32, gy=24, parity=None):
    """Read active pixels using verified layout, not width*height byte framing."""
    if fmt not in ('UYVY', 'GRAY8'):
        raise ValueError('unsupported diagnostic pixel format')
    if any(type(v) is not int for v in (width, height, stride, offset, gx, gy)):
        raise ValueError('layout must use integers')
    if not (1 <= gx <= width <= 4096 and 1 <= gy <= height <= 2160 and offset >= 0):
        raise ValueError('invalid layout/grid bounds')
    step = 2 if fmt == 'UYVY' else 1
    component = (1 if parity is None else parity) if fmt == 'UYVY' else 0
    if component not in (0, 1) or (fmt == 'UYVY' and width % 2):
        raise ValueError('invalid packed format/component')
    if stride < width * step or offset + (height - 1) * stride + width * step > len(data):
        raise ValueError('stride/offset/visible extent exceeds buffer')
    values = []
    for row in range(gy):
        y = height * (row + 1) // (gy + 1)
        for col in range(gx):
            x = width * (col + 1) // (gx + 1)
            values.append(data[offset + y * stride + x * step + component])
    return bytes(values)


def scalar_metrics(current, previous=None, gx=32, gy=24):
    """No image/grid leaves this function: only aggregate diagnostics and a hash."""
    if not current or len(current) != gx * gy:
        raise ValueError('invalid sample grid')
    out = {'grid_mean': round(sum(current) / len(current), 3), 'grid_min': min(current),
           'grid_max': max(current), 'sample_hash': hashlib.sha256(current).hexdigest()[:16]}
    if previous is None:
        out['difference'] = None
        return out
    if len(previous) != len(current):
        raise ValueError('sample layout changed')
    delta = [c - p for c, p in zip(current, previous)]
    shift = statistics.median(delta)
    residual = [abs(d - shift) for d in delta]
    local = []
    for y in range(max(0, gy - 2)):
        for x in range(max(0, gx - 2)):
            local.append(sum(residual[(y + dy) * gx + x + dx] for dy in range(3) for dx in range(3)) / 9)
    out['difference'] = {
        'mean_abs': round(sum(abs(d) for d in delta) / len(delta), 3),
        'signed_median': shift,
        'changed_pct_gt20': round(100 * sum(abs(d) > 20 for d in delta) / len(delta), 3),
        'median_residual_changed_pct_gt20': round(100 * sum(d > 20 for d in residual) / len(delta), 3),
        'max_3x3_mean_abs_residual': round(max(local, default=0), 3),
    }
    return out


def frame_layout(caps, buffer, GstVideo):
    info = GstVideo.VideoInfo.new_from_caps(caps)
    if info is None or int(info.finfo.n_planes) != 1:
        raise ValueError('single-plane system video required')
    fmt = caps.get_structure(0).get_string('format')
    if fmt not in ('UYVY', 'GRAY8') or buffer.n_memory() != 1:
        raise ValueError('unsupported format or noncontiguous memory')
    meta = GstVideo.buffer_get_video_meta(buffer)
    if meta is not None:
        if (int(meta.n_planes) != 1 or int(meta.width) != int(info.width) or
                int(meta.height) != int(info.height) or meta.format != info.finfo.format):
            raise ValueError('buffer video metadata differs from caps')
        stride, offset = int(meta.stride[0]), int(meta.offset[0])
        origin = 'GstVideoMeta'
    else:
        stride, offset = int(info.stride[0]), int(info.offset[0])
        origin = 'GstVideoInfo-no-buffer-override'
    return {'format': fmt, 'width': int(info.width), 'height': int(info.height),
            'stride': stride, 'offset': offset, 'buffer_bytes': int(buffer.get_size()),
            'layout_source': origin}


def pipeline_description(args):
    # Native comparator is explicitly CPU/MMAP. Gray-auto preserves the observed
    # conversion path instead of silently forcing SystemMemory there.
    io_mode = args.io_mode or ('mmap' if args.mode == 'native' else 'auto')
    source = f'v4l2src name=camera device=/dev/video10 io-mode={io_mode}'
    if args.mode == 'native':
        source += (f' ! video/x-raw,format=UYVY,width={args.input_width},'
                   f'height={args.input_height},framerate={args.input_fps}/1')
    if args.mode == 'gray':
        source += (f' ! videoconvert ! videoscale ! videorate drop-only=true ! '
                   f'video/x-raw,format=GRAY8,width={args.width},height={args.height},framerate=5/1')
    return source + ' ! appsink name=samples max-buffers=1 drop=true sync=false wait-on-eos=false'


def capture(args):
    try:
        import gi
        gi.require_version('Gst', '1.0')
        gi.require_version('GstVideo', '1.0')
        from gi.repository import Gst, GstVideo
    except (ImportError, ValueError) as error:
        raise ValueError('GStreamer Gst/GstVideo Python GI is required for capture; plan/tests need none') from error
    Gst.init(None)
    pipeline = Gst.parse_launch(pipeline_description(args))
    sink = pipeline.get_by_name('samples')
    camera = pipeline.get_by_name('camera')
    previous, last_pts, layout_seen = {}, None, None
    started, samples, last_sample = None, 0, None
    request_time = time.monotonic()
    hard_deadline = request_time + args.seconds + 3
    def stop(*_):
        raise SystemExit(130)
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    try:
        if pipeline.set_state(Gst.State.PLAYING) == Gst.StateChangeReturn.FAILURE:
            raise ValueError('pipeline failed to start')
        while time.monotonic() < hard_deadline:
            if started is not None and time.monotonic() - started >= args.seconds:
                break
            sample = sink.emit('try-pull-sample', int(.5 * Gst.SECOND))
            if sample is None:
                message = pipeline.get_bus().pop_filtered(Gst.MessageType.ERROR | Gst.MessageType.EOS)
                if message is not None:
                    if message.type == Gst.MessageType.ERROR:
                        error, _ = message.parse_error()
                        raise ValueError('pipeline error: ' + str(error))
                    raise ValueError('camera ended before diagnostic duration')
                print(json.dumps({'event': 'no-sample', 'elapsed_ms': round((time.monotonic()-request_time)*1000)}), flush=True)
                if last_sample is not None and time.monotonic()-last_sample > 2:
                    raise ValueError('camera sample delivery stalled for more than two seconds')
                continue
            buffer, caps = sample.get_buffer(), sample.get_caps()
            layout = frame_layout(caps, buffer, GstVideo)
            if layout_seen is not None and layout != layout_seen:
                raise ValueError('layout changed while sampling')
            layout_seen = layout
            now = time.monotonic()
            last_sample = now
            if started is None:
                started = now
            elapsed = now - started
            phases = ('clear', 'cover-lens', 'clear') if args.stimulus == 'cover' else ('still', 'wave', 'still')
            phase = phases[min(2, int(elapsed / (args.seconds / 3)))]
            ok, mapped = buffer.map(Gst.MapFlags.READ)
            if not ok:
                raise ValueError('buffer map failed')
            try:
                values = sample_grid(mapped.data, layout['format'], layout['width'], layout['height'], layout['stride'], layout['offset'])
                summaries = {'declared_luma': scalar_metrics(values, previous.get('declared_luma'))}
                previous['declared_luma'] = values
                if layout['format'] == 'UYVY':
                    alternate = sample_grid(mapped.data, 'UYVY', layout['width'], layout['height'], layout['stride'], layout['offset'], parity=0)
                    summaries['alternate_byte_parity_NOT_assumed_luma'] = scalar_metrics(alternate, previous.get('alternate'))
                    previous['alternate'] = alternate
            finally:
                buffer.unmap(mapped)
            pts = None if buffer.pts == Gst.CLOCK_TIME_NONE else int(buffer.pts)
            record = {'schema': 1, 'mode': args.mode, 'phase': phase, 'sample': samples,
                      'elapsed_ms': round(elapsed * 1000), 'pts_ns': pts,
                      'pts_advanced': None if last_pts is None or pts is None else pts > last_pts,
                      'source_caps': camera.get_static_pad('src').get_current_caps().to_string(),
                      'requested_io_mode': args.io_mode or ('mmap' if args.mode == 'native' else 'auto'),
                      'layout': layout, 'summaries': summaries}
            print(json.dumps(record, allow_nan=False), flush=True)
            last_pts = pts
            samples += 1
            time.sleep(min(.2, max(0, args.seconds - elapsed)))
        if not samples:
            raise ValueError('no camera samples received')
        print(json.dumps({'event': 'complete', 'samples': samples, 'seconds': args.seconds,
                          'presence_published': False, 'images_saved': False}), flush=True)
    finally:
        pipeline.set_state(Gst.State.NULL)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--capture', action='store_true', help='perform the separately agreed watched camera operation')
    parser.add_argument('--mode', choices=('native', 'gray'), default='native')
    parser.add_argument('--io-mode', choices=('auto', 'mmap'), help='default native=mmap, gray=original auto path')
    parser.add_argument('--stimulus', choices=('cover', 'wave'), default='cover')
    parser.add_argument('--seconds', type=float, default=12)
    parser.add_argument('--input-width', type=int, default=1920)
    parser.add_argument('--input-height', type=int, default=1080)
    parser.add_argument('--input-fps', type=int, default=30)
    parser.add_argument('--width', type=int, default=96)
    parser.add_argument('--height', type=int, default=72)
    args = parser.parse_args()
    if not math.isfinite(args.seconds) or not 3 <= args.seconds <= 30:
        parser.error('seconds must be finite in [3,30]')
    if not (32 <= args.width <= 320 and 24 <= args.height <= 240 and args.input_width % 2 == 0 and
            32 <= args.input_width <= 4096 and 24 <= args.input_height <= 2160 and 1 <= args.input_fps <= 60):
        parser.error('invalid bounded dimensions/rate')
    if not args.capture:
        print(json.dumps({'operation': 'PLAN ONLY; no camera/GI/pipeline opened',
                          'pipeline': pipeline_description(args), 'seconds': args.seconds,
                          'stimulus': args.stimulus, 'images_saved': False, 'presence_published': False}))
        return
    capture(args)


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError) as error:
        raise SystemExit('diagnostic stopped: ' + str(error))

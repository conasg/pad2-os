# SPDX-License-Identifier: GPL-2.0-or-later
"""Standard DMA-BUF handoff to hardware video encoding and still JPEG output."""
import ctypes as C
import itertools
import logging
import os
from pathlib import Path
import struct
import threading
import uuid
from datetime import datetime

import gi
for name in ['Gst', 'GstVideo', 'GstAllocators']:
    gi.require_version(name, '1.0')
from gi.repository import Gst, GstVideo, GstAllocators, GLib

LOG = logging.getLogger(__name__)
Gst.init(None)
_WEAK = {}
_IDS = itertools.count(1)
_LOCK = threading.Lock()
_GST = C.CDLL('libgstreamer-1.0.so.0')
_WEAK_CALLBACK = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)


@_WEAK_CALLBACK
def _buffer_gone(key, _):
    with _LOCK:
        frame = _WEAK.pop(key, None)
    if frame:
        frame.release_later()


_GST.gst_mini_object_weak_ref.argtypes = [C.c_void_p, _WEAK_CALLBACK, C.c_void_p]
_GST.gst_mini_object_weak_ref.restype = None


def video_caps(width, height):
    # GstVideoColorimetry: full range, BT.601 matrix, sRGB transfer, Rec.709 primaries.
    return Gst.Caps.from_string(f'video/x-raw,format=NV12,width={width},height={height},'
                                'framerate=30/1,colorimetry=(string)1:4:7:1')


def shared_buffer(frame, pts):
    """The encoder's final input reference, not push-buffer return, releases us."""
    allocator = GstAllocators.DmaBufAllocator.new()
    buffer = Gst.Buffer.new()
    offsets, cursor = [], 0
    for plane in frame.buffer.planes:
        fd = os.dup(plane.fd)
        try:
            memory = GstAllocators.DmaBufAllocator.alloc(allocator, fd, plane.offset + plane.length)
        except Exception:
            os.close(fd)
            raise
        if memory is None:
            os.close(fd)
            raise RuntimeError('Could not share the camera image with the encoder')
        buffer.append_memory(memory)
        offsets.append(cursor + plane.offset)
        cursor += plane.offset + plane.length
    GstVideo.buffer_add_video_meta_full(buffer, GstVideo.VideoFrameFlags.NONE,
                                        GstVideo.VideoFormat.NV12, frame.width, frame.height,
                                        2, offsets + [0, 0], [frame.stride, frame.stride, 0, 0])
    buffer.pts = pts
    buffer.dts = Gst.CLOCK_TIME_NONE
    buffer.duration = Gst.SECOND // 30
    buffer.offset = frame.sequence
    key = next(_IDS)
    with _LOCK:
        _WEAK[key] = frame.retain()
    _GST.gst_mini_object_weak_ref(hash(buffer), _buffer_gone, key)
    return buffer


def reserve_path(directory, suffix):
    directory = Path(directory)
    missing = []
    ancestor = directory
    while not ancestor.exists():
        missing.append(ancestor)
        ancestor = ancestor.parent
    directory.mkdir(parents=True, exist_ok=True)
    for created in reversed(missing):
        sync_directory(created.parent)
    for _ in range(8):
        name = datetime.now().strftime('%Y%m%d_%H%M%S') + '_' + uuid.uuid4().hex[:8] + suffix
        final = directory / name
        temporary = directory / ('.' + name + '.part')
        if final.exists():
            continue
        try:
            fd = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
            os.close(fd)
            return final, temporary
        except FileExistsError:
            continue
    raise RuntimeError('Could not create a new capture file')


def sync_directory(directory):
    fd = os.open(directory, os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def encoder_device():
    for node in Path('/sys/class/video4linux').glob('video*'):
        if (node / 'name').read_text().strip() in ('qcom-iris-encoder', 'Iris Encoder'):
            return '/dev/' + node.name
    raise RuntimeError('The hardware video encoder is unavailable')


def audio_sources():
    monitor = Gst.DeviceMonitor.new()
    monitor.add_filter('Audio/Source', None)
    if not monitor.start():
        return []
    result = []
    try:
        for device in monitor.get_devices():
            props = device.get_properties()
            if props is None:
                continue
            name = props.get_string('device.name') or props.get_string('node.name')
            kind = props.get_string('device.class')
            if name and not name.endswith('.monitor') and kind != 'monitor':
                result.append((name, device.get_display_name()))
    finally:
        monitor.stop()
    return result


class Output:
    def __init__(self, directory, suffix, on_done, on_error):
        self.path, self.temporary = reserve_path(directory, suffix)
        self.on_done, self.on_error = on_done, on_error
        self.pipeline = self.source = None
        self.accepting = True
        self.finished = False
        self.timeout = 0
        self.frames = 0
        self.first_timestamp = self.last_timestamp = None

    def watch(self):
        bus = self.pipeline.get_bus()
        bus.add_signal_watch()
        self.bus = bus
        self.message_handler = bus.connect('message', self._message)

    def _message(self, _, message):
        if self.finished:
            return
        if message.type == Gst.MessageType.ERROR:
            error, detail = message.parse_error()
            LOG.error('Media output error: %s; %s', error, detail)
            self.abort(str(error))
        elif message.type == Gst.MessageType.EOS:
            self._complete()

    def shutdown(self):
        self.accepting = False
        if self.timeout:
            GLib.source_remove(self.timeout)
            self.timeout = 0
        if self.pipeline:
            self.pipeline.set_state(Gst.State.NULL)
            self.pipeline.get_state(5 * Gst.SECOND)
        if hasattr(self, 'bus'):
            self.bus.disconnect(self.message_handler)
            self.bus.remove_signal_watch()
        self.pipeline = self.source = None

    def abort(self, error):
        if self.finished:
            return
        self.finished = True
        self.shutdown()
        LOG.error('Capture not finalized, partial file retained: %s', self.temporary)
        self.on_error(error)

    def _timeout(self):
        self.timeout = 0
        self.abort('The encoder did not finish saving the capture')
        return False

    def _complete(self):
        if self.finished:
            return
        self.finished = True
        self.shutdown()
        try:
            self.finalize()
            # The temporary file was created exclusively by this instance. Link
            #avoids overwriting even an unexpectedly colliding destination.
            os.link(self.temporary, self.path)
            self.temporary.unlink()
            # File fsync alone does not persist the published name. Report
            # "saved" only after the directory changes survive a hard reset.
            sync_directory(self.path.parent)
            LOG.info('capture-saved path=%s frames=%s', self.path, self.frames)
            self.on_done(self.path)
        except Exception as error:
            self.on_error(str(error))

    def finalize(self):
        if self.temporary.stat().st_size == 0:
            raise RuntimeError('The encoder produced an empty capture')
        with self.temporary.open('rb') as stream:
            os.fsync(stream.fileno())


class Recording(Output):
    def __init__(self, frame, directory, on_done, on_error, audio_source=None, test_audio=False):
        super().__init__(directory, '.mp4', on_done, on_error)
        self.base_time = frame.timestamp
        self.rotation = frame.rotation
        self.audio_source = audio_source
        level = '5.1' if frame.width >= 3840 else '4.2'
        audio = ''
        if audio_source or test_audio:
            audio = (' audiotestsrc name=audio is-live=true wave=sine' if test_audio else
                     ' pulsesrc name=audio do-timestamp=true')
            audio += (' ! audioconvert ! audioresample ! audio/x-raw,rate=48000,channels=2 '
                      '! voaacenc bitrate=128000 ! aacparse ! queue ! mux.')
        description = ('appsrc name=camera is-live=true format=time block=false max-buffers=4 max-bytes=0 '
                       '! queue max-size-buffers=4 max-size-bytes=0 max-size-time=0 '
                       '! v4l2h264enc name=encoder output-io-mode=auto capture-io-mode=mmap '
                       f'! video/x-h264,profile=high,level=(string){level} '
                       '! h264parse name=parser ! queue ! mux. '
                       'mp4mux name=mux faststart=true ! filesink name=file' + audio)
        try:
            self.pipeline = Gst.parse_launch(description)
            self.source = self.pipeline.get_by_name('camera')
            self.source.set_property('caps', video_caps(frame.width, frame.height))
            self.pipeline.get_by_name('file').set_property('location', str(self.temporary))
            encoder = self.pipeline.get_by_name('encoder')
            # GStreamer's probed encoder factory is bound to its V4L2 node;
            # its device property is read-only. Verify the selected hardware.
            if os.path.realpath(encoder.get_property('device')) != os.path.realpath(encoder_device()):
                raise RuntimeError('The video encoder selected a different device')
            bitrate = 40000000 if frame.width >= 3840 else 16000000 if frame.width >= 1920 else 8000000
            encoder.set_property('extra-controls', Gst.Structure.new_from_string(
                f'controls,video_peak_bitrate={bitrate * 5 // 4},video_bitrate={bitrate},'
                'video_b_frames=0,video_gop_size=59'))
            self.audio = self.pipeline.get_by_name('audio')
            if audio_source:
                self.audio.set_property('device', audio_source)
            self.orientation_sent = False
            self.pipeline.get_by_name('parser').get_static_pad('src').add_probe(
                Gst.PadProbeType.BUFFER, self._orientation)
            # Both live sources use this monotonic time origin. Camera PTS uses
            #the physical frame timestamp, not the time an app callback ran.
            self.pipeline.use_clock(Gst.SystemClock.obtain())
            self.pipeline.set_start_time(Gst.CLOCK_TIME_NONE)
            self.pipeline.set_base_time(self.base_time)
            self.watch()
            if self.pipeline.set_state(Gst.State.PLAYING) == Gst.StateChangeReturn.FAILURE:
                raise RuntimeError('Could not start hardware video recording')
            self.push(frame)
        except Exception:
            self.shutdown()
            raise

    def _orientation(self, pad, _):
        if not self.orientation_sent:
            self.orientation_sent = True
            tags = Gst.TagList.new_empty()
            tags.add_value(Gst.TagMergeMode.REPLACE, Gst.TAG_IMAGE_ORIENTATION,
                           {0: 'rotate-0', 90: 'rotate-90', 180: 'rotate-180', 270: 'rotate-270'}[self.rotation])
            pad.push_event(Gst.Event.new_tag(tags))
        return Gst.PadProbeReturn.OK

    def push(self, frame):
        if not self.accepting:
            return
        if self.last_timestamp is not None and frame.timestamp <= self.last_timestamp:
            raise RuntimeError('Video frame timestamps are not increasing')
        pts = frame.timestamp - self.base_time
        if pts < 0:
            raise RuntimeError('The camera and recorder do not share a time origin')
        buffer = shared_buffer(frame, pts)
        result = self.source.emit('push-buffer', buffer)
        if result != Gst.FlowReturn.OK:
            raise RuntimeError('The video encoder stopped accepting frames')
        self.frames += 1
        self.first_timestamp = self.first_timestamp or frame.timestamp
        self.last_timestamp = frame.timestamp

    def stop(self):
        if not self.accepting:
            return
        self.accepting = False
        self.source.emit('end-of-stream')
        if self.audio:
            self.audio.send_event(Gst.Event.new_eos())
        self.timeout = GLib.timeout_add_seconds(10, self._timeout)


class Photo(Output):
    def __init__(self, frame, directory, on_done, on_error):
        super().__init__(directory, '.jpg', on_done, on_error)
        self.rotation = frame.rotation
        try:
            # ISP/demosaic/colour/shading are already hardware processed. This
            #single still uses CPU JPEG encoding; there is no CPU video filter.
            self.pipeline = Gst.parse_launch('appsrc name=camera format=time '
                '! videoconvert ! video/x-raw,format=I420 ! jpegenc quality=95 '
                '! filesink name=file')
            self.source = self.pipeline.get_by_name('camera')
            self.source.set_property('caps', video_caps(frame.width, frame.height))
            self.pipeline.get_by_name('file').set_property('location', str(self.temporary))
            self.watch()
            if self.pipeline.set_state(Gst.State.PLAYING) == Gst.StateChangeReturn.FAILURE:
                raise RuntimeError('Could not start photo encoding')
            if self.source.emit('push-buffer', shared_buffer(frame, 0)) != Gst.FlowReturn.OK:
                raise RuntimeError('The image encoder could not accept the photo')
            self.frames = 1
            self.source.emit('end-of-stream')
            self.timeout = GLib.timeout_add_seconds(10, self._timeout)
        except Exception:
            self.shutdown()
            raise

    def finalize(self):
        super().finalize()
        # EXIF orientation preserves native pixels and is understood by ordinary
        #photo applications; inserting it does not decode/recompress the JPEG.
        orientation = {0: 1, 90: 6, 180: 3, 270: 8}[self.rotation]
        tiff = b'II' + struct.pack('<HIH', 42, 8, 1)
        tiff += struct.pack('<HHI', 0x0112, 3, 1) + struct.pack('<H', orientation) + bytes(2) + bytes(4)
        payload = b'Exif\0\0' + tiff
        data = self.temporary.read_bytes()
        if not data.startswith(b'\xff\xd8'):
            raise RuntimeError('The image encoder did not produce a JPEG')
        with self.temporary.open('wb') as stream:
            stream.write(data[:2] + b'\xff\xe1' + struct.pack('>H', len(payload) + 2) + payload + data[2:])
            stream.flush()
            os.fsync(stream.fileno())

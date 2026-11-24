# SPDX-License-Identifier: GPL-2.0-or-later
"""Standard libcamera capture and explicit shared-frame lifetimes.

No private sensor/ISP ioctl or compressed pixel format is used by this app.
All methods and final frame-release callbacks run on the GLib main context.
"""
import gc
import itertools
import logging
import time

import gi
gi.require_version('GLib', '2.0')
from gi.repository import GLib
import libcamera as lc

LOG = logging.getLogger(__name__)
GENERATIONS = itertools.count(1)


class Frame:
    """A completed request may be recycled only after every consumer releases it."""
    def __init__(self, session, request):
        self.session = session
        self.request = request
        self.buffer = next(iter(request.buffers.values()))
        self.metadata = dict(request.metadata)
        self.timestamp = self.buffer.metadata.timestamp
        self.sequence = self.buffer.metadata.sequence
        self.width, self.height = session.size
        self.stride = session.stride
        self.rotation = session.rotation
        self.clients = 1
        session.leases[request.cookie] = self

    def retain(self):
        if self.clients < 1:
            raise RuntimeError('Retaining an already released camera frame')
        self.clients += 1
        return self

    def release_later(self, *_):
        GLib.idle_add(self.release)

    def release(self):
        if self.clients < 1:
            LOG.error('Duplicate frame release, cookie=%s', self.request.cookie)
            return False
        self.clients -= 1
        if self.clients:
            return False
        session = self.session
        session.leases.pop(self.request.cookie)
        if session.running:
            try:
                session.queue(self.request)
            except Exception as error:
                session.controller.fail(error)
        session.finish_stop()
        self.request = self.buffer = self.session = None
        return False


class Session:
    def __init__(self, controller, camera, role, size, controls):
        self.controller, self.camera = controller, camera
        self.generation = next(GENERATIONS)
        self.running = False
        self.acquired = False
        self.stopping = False
        self.close_callback = None
        self.leases = {}
        self.requests = []
        self.allocator = self.configuration = self.stream = None
        self.pending_controls = {}
        self.requested_controls = dict(controls)
        self.frame_count = 0
        self.first_timestamp = self.last_timestamp = 0
        self.last_sequence = None
        self.gaps = 0
        if controller.acquired_camera is not camera:
            raise RuntimeError('The camera session does not own its device')
        self.acquired = True
        try:
            config = camera.generate_configuration([role])
            if config is None or len(config) != 1:
                raise RuntimeError('The camera cannot provide the requested stream')
            cfg = config.at(0)
            cfg.pixel_format = lc.PixelFormat('NV12')
            if size is not None:
                cfg.size = lc.Size(*size)
            wanted = (cfg.size.width, cfg.size.height)
            cfg.color_space = lc.ColorSpace.Sycc()
            cfg.buffer_count = 6
            status = config.validate()
            if status != lc.CameraConfiguration.Status.Valid or (cfg.size.width, cfg.size.height) != wanted:
                raise RuntimeError('The requested camera format is unavailable')
            camera.configure(config)
            self.configuration, self.stream = config, cfg.stream
            self.size = (cfg.size.width, cfg.size.height)
            self.stride = cfg.stride
            orientations = {lc.Orientation.Rotate0: 0, lc.Orientation.Rotate90: 90,
                            lc.Orientation.Rotate180: 180, lc.Orientation.Rotate270: 270}
            if config.orientation not in orientations:
                raise RuntimeError('The camera requires an unsupported mirrored orientation')
            self.rotation = orientations[config.orientation]
            self.allocator = lc.FrameBufferAllocator(camera)
            self.allocator.allocate(self.stream)
            for index, buffer in enumerate(self.allocator.buffers(self.stream)):
                if len(buffer.planes) != 2:
                    raise RuntimeError('The camera did not provide two NV12 image planes')
                for plane, height in zip(buffer.planes, (self.size[1], self.size[1] // 2)):
                    if plane.length < self.stride * height:
                        raise RuntimeError('The camera image plane is shorter than its format')
                request = camera.create_request((self.generation << 32) | index)
                request.add_buffer(self.stream, buffer)
                self.requests.append(request)
            start = {lc.controls.FrameDurationLimits: (33333, 100000) if role == lc.StreamRole.StillCapture else (33333, 33333)}
            start.update(controls)
            camera.start(start)
            self.running = True
            for index, request in enumerate(self.requests):
                if index == 0:
                    for control, value in controls.items():
                        request.set_control(control, value)
                camera.queue_request(request)
            LOG.info('capture-start generation=%s camera=%s role=%s size=%s stride=%s rotation=%s',
                     self.generation, camera.id, role, self.size, self.stride, self.rotation)
        except Exception:
            # Camera.start() cleans up its partial stream on an error. A running
            #stream must be stopped before releasing any imported/exported FD.
            if self.running:
                self.running = False
                camera.stop()
                controller.drain()
            self.requests.clear()
            self.allocator = self.configuration = self.stream = None
            gc.collect()
            self.acquired = False
            raise

    @property
    def fps(self):
        if self.frame_count < 2 or self.last_timestamp <= self.first_timestamp:
            return 0.0
        return (self.frame_count - 1) * 1e9 / (self.last_timestamp - self.first_timestamp)

    def queue(self, request):
        request.reuse()
        controls, self.pending_controls = self.pending_controls, {}
        for control, value in controls.items():
            request.set_control(control, value)
        self.camera.queue_request(request)

    def ready(self, request):
        if not self.running:
            return
        if request.status == lc.Request.Status.Cancelled:
            self.controller.fail(RuntimeError('The camera interrupted capture'))
            return
        if request.status != lc.Request.Status.Complete:
            self.controller.fail(RuntimeError('The camera returned an incomplete frame'))
            return
        buffer = next(iter(request.buffers.values()))
        if buffer.metadata.status != lc.FrameMetadata.Status.Success:
            self.controller.fail(RuntimeError('The camera could not process a frame'))
            return
        if self.last_sequence is not None:
            if buffer.metadata.sequence <= self.last_sequence or buffer.metadata.timestamp <= self.last_timestamp:
                self.controller.fail(RuntimeError('Camera frame order was lost'))
                return
            self.gaps += buffer.metadata.sequence - self.last_sequence - 1
        self.last_sequence = buffer.metadata.sequence
        self.last_timestamp = buffer.metadata.timestamp
        self.frame_count += 1
        if self.frame_count == 1:
            self.first_timestamp = self.last_timestamp
        frame = Frame(self, request)
        try:
            self.controller.on_frame(frame)
        except Exception as error:
            self.controller.fail(error)
        finally:
            frame.release()

    def stop(self, callback=None):
        if not self.acquired:
            if callback:
                GLib.idle_add(callback)
            return
        self.close_callback = callback
        if self.stopping:
            self.finish_stop()
            return
        self.stopping = True
        if self.running:
            self.running = False
            self.camera.stop()
            self.controller.drain()
        LOG.info('capture-stop generation=%s frames=%s fps=%.6f gaps=%s leases=%s',
                 self.generation, self.frame_count, self.fps, self.gaps, len(self.leases))
        self.finish_stop()

    def finish_stop(self):
        if not self.stopping or self.leases or not self.acquired:
            return
        # Python request objects keep their FrameBuffers/allocator alive. Drain
        #the manager's completed queue before dropping those final references.
        self.controller.drain()
        self.requests.clear()
        self.allocator = self.configuration = self.stream = None
        gc.collect()
        self.acquired = False
        callback, self.close_callback = self.close_callback, None
        if callback:
            GLib.idle_add(callback)


class Controller:
    def __init__(self, on_frame, on_error):
        self.manager = lc.CameraManager.singleton()
        self.cameras = list(self.manager.cameras)
        self.on_frame, self.on_error = on_frame, on_error
        self.session = None
        self.acquired_camera = None
        self.pending_open = None
        self.watch = GLib.io_add_watch(self.manager.event_fd, GLib.IO_IN, self._event)

    def _event(self, *_):
        self.drain()
        return True

    def drain(self):
        for request in self.manager.get_ready_requests():
            session = self.session
            if session and request.cookie >> 32 == session.generation:
                session.ready(request)

    def open(self, camera, role, size, controls, callback=None):
        self.pending_open = (camera, role, size, controls, callback)
        if self.session:
            self.session.stop(self._open_pending)
        else:
            self._open_pending()

    def _open_pending(self):
        pending = self.pending_open
        if pending is None:
            return False
        # Stop completion may already be queued when a newer open request
        # arrives. A duplicate callback must preserve the new live session;
        # pending configuration must also wait for the old buffer leases.
        if self.session and self.session.acquired:
            self.session.stop(self._open_pending)
            return False
        self.session = None
        self.pending_open = None
        camera, role, size, controls, callback = pending
        try:
            if self.acquired_camera is not camera:
                # Keep the shared media-device lock across an internal-camera
                # switch. Both streams are stopped; this transfers ownership
                # without exposing a gap to another CameraManager's discovery.
                camera.acquire()
                previous = self.acquired_camera
                self.acquired_camera = camera
                if previous:
                    previous.release()
            self.session = Session(self, camera, role, size, controls)
            if callback:
                callback(self.session)
        except Exception as error:
            self.fail(error)
        return False

    def set_controls(self, controls):
        if self.pending_open:
            camera, role, size, previous, callback = self.pending_open
            self.pending_open = (camera, role, size, {**previous, **controls}, callback)
        if self.session and self.session.running:
            changed = {key: value for key, value in controls.items() if self.session.requested_controls.get(key) != value}
            if changed:
                # Mode changes and their numeric targets form one snapshot.
                # Automatic control may have moved since these values were
                # last requested, so send the targets again on entering manual.
                self.session.pending_controls.update(controls)
                self.session.requested_controls.update(controls)

    def release_camera(self):
        if self.acquired_camera:
            self.acquired_camera.release()
            self.acquired_camera = None

    def close(self, callback=None):
        def disposed():
            if self.watch is not None:
                GLib.source_remove(self.watch)
                self.watch = None
            self.cameras.clear()
            self.manager = None
            gc.collect()
            if callback:
                GLib.idle_add(callback)
            return False
        self.stop(disposed)

    def stop(self, callback=None, release=True):
        self.pending_open = None
        if not self.session:
            if release:
                self.release_camera()
            if callback:
                GLib.idle_add(callback)
            return
        stopped = self.session
        def closed():
            if self.session is stopped:
                self.session = None
                if release:
                    self.release_camera()
            if callback:
                callback()
            return False
        self.session.stop(closed)

    def fail(self, error):
        LOG.exception('Camera operation failed', exc_info=error)
        self.on_error(str(error))

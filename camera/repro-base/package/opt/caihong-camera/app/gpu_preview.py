# SPDX-License-Identifier: GPL-2.0-or-later
"""GPU-only linear NV12 preview with explicit full-range BT.601 import.

GTK4.18's ordinary DMA-BUF importer hardcodes narrow range. Import explicitly
inside a GLES area instead. A camera frame is released only after the GPU fence
for the conversion draw signals; no CPU pixel mapping or upload is performed.
"""
import ctypes as C
import logging
import os
from pathlib import Path

import gi
gi.require_version('Gtk', '4.0')
gi.require_version('Gdk', '4.0')
from gi.repository import Gtk, Gdk, GLib

LOG = logging.getLogger(__name__)
U, I, P = C.c_uint, C.c_int, C.c_void_p


class GL:
    def __init__(self):
        self.lib = C.CDLL('libGLESv2.so.2')
        self.egl = C.CDLL('libEGL.so.1')
        self.egl.eglGetProcAddress.argtypes = [C.c_char_p]
        self.egl.eglGetProcAddress.restype = P
        self.egl.eglGetCurrentDisplay.restype = P
        self.egl.eglGetError.restype = U
        signatures = {
            'glGetString': (C.c_char_p, [U]), 'glGetError': (U, []),
            'glCreateShader': (U, [U]),
            'glShaderSource': (None, [U, I, C.POINTER(C.c_char_p), C.POINTER(I)]),
            'glCompileShader': (None, [U]), 'glGetShaderiv': (None, [U, U, C.POINTER(I)]),
            'glGetShaderInfoLog': (None, [U, I, C.POINTER(I), P]),
            'glDeleteShader': (None, [U]), 'glCreateProgram': (U, []),
            'glAttachShader': (None, [U, U]), 'glLinkProgram': (None, [U]),
            'glGetProgramiv': (None, [U, U, C.POINTER(I)]),
            'glGetProgramInfoLog': (None, [U, I, C.POINTER(I), P]),
            'glDeleteProgram': (None, [U]), 'glUseProgram': (None, [U]),
            'glGetUniformLocation': (I, [U, C.c_char_p]), 'glUniform1i': (None, [I, I]),
            'glGenTextures': (None, [I, C.POINTER(U)]),
            'glDeleteTextures': (None, [I, C.POINTER(U)]),
            'glActiveTexture': (None, [U]), 'glBindTexture': (None, [U, U]),
            'glTexParameteri': (None, [U, U, I]),
            'glViewport': (None, [I, I, I, I]), 'glClearColor': (None, [C.c_float] * 4),
            'glClear': (None, [U]), 'glDisable': (None, [U]),
            'glDrawArrays': (None, [U, I, I]), 'glFlush': (None, []), 'glFinish': (None, []),
            'glFenceSync': (P, [U, U]), 'glClientWaitSync': (U, [P, U, C.c_uint64]),
            'glDeleteSync': (None, [P]),
        }
        for name, (result, args) in signatures.items():
            function = getattr(self.lib, name)
            function.restype, function.argtypes = result, args
            setattr(self, name, function)
        self.create_image = self.extension('eglCreateImageKHR', P, [P, P, U, P, C.POINTER(I)])
        self.destroy_image = self.extension('eglDestroyImageKHR', U, [P, P])
        self.image_target = self.extension('glEGLImageTargetTexture2DOES', None, [U, P])
        self.display = self.egl.eglGetCurrentDisplay()
        if not self.display:
            raise RuntimeError('The preview does not have an EGL display')
        renderer = self.glGetString(0x1F01)
        LOG.info('gpu-preview renderer=%s version=%s', renderer, self.glGetString(0x1F02))
        if not renderer or any(name in renderer.lower() for name in (b'llvmpipe', b'softpipe', b'swrast')):
            raise RuntimeError('Hardware graphics are unavailable; restart with matching graphics drivers')

    def extension(self, name, result, args):
        address = self.egl.eglGetProcAddress(name.encode())
        if not address:
            raise RuntimeError('The graphics driver lacks ' + name)
        return C.CFUNCTYPE(result, *args)(address)

    def shader(self, kind, source):
        shader = self.glCreateShader(kind)
        text = C.c_char_p(source.encode())
        self.glShaderSource(shader, 1, C.byref(text), None)
        self.glCompileShader(shader)
        status = I()
        self.glGetShaderiv(shader, 0x8B81, C.byref(status))
        if not status.value:
            message = C.create_string_buffer(4096)
            self.glGetShaderInfoLog(shader, len(message), None, message)
            self.glDeleteShader(shader)
            raise RuntimeError(message.value.decode(errors='replace'))
        return shader

    def program(self):
        vertex = self.shader(0x8B31, '''#version 300 es
        out vec2 uv;
        void main() {
            vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
            uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
        }''')
        fragment = self.shader(0x8B30, '''#version 300 es
        #extension GL_OES_EGL_image_external_essl3 : require
        precision highp float;
        uniform samplerExternalOES image;
        uniform int rotation;
        in vec2 uv;
        out vec4 color;
        void main() {
            vec2 p = vec2(uv.x, 1.0 - uv.y);
            if (rotation == 180) p = vec2(1.0 - p.x, 1.0 - p.y);
            else if (rotation == 90) p = vec2(p.y, 1.0 - p.x);
            else if (rotation == 270) p = vec2(1.0 - p.y, p.x);
            color = texture(image, p);
        }''')
        program = self.glCreateProgram()
        self.glAttachShader(program, vertex)
        self.glAttachShader(program, fragment)
        self.glLinkProgram(program)
        self.glDeleteShader(vertex)
        self.glDeleteShader(fragment)
        status = I()
        self.glGetProgramiv(program, 0x8B82, C.byref(status))
        if not status.value:
            message = C.create_string_buffer(4096)
            self.glGetProgramInfoLog(program, len(message), None, message)
            self.glDeleteProgram(program)
            raise RuntimeError(message.value.decode(errors='replace'))
        return program

    def import_frame(self, frame):
        planes = frame.buffer.planes
        attrs = [0x3057, frame.width, 0x3056, frame.height, 0x3271, int.from_bytes(b'NV12', 'little'),
                 0x3272, planes[0].fd, 0x3273, planes[0].offset, 0x3274, frame.stride,
                 0x3275, planes[1].fd, 0x3276, planes[1].offset, 0x3277, frame.stride,
                 0x327B, 0x327F, 0x327C, 0x3282, 0x3038]
        image = self.create_image(self.display, None, 0x3270, None, (I * len(attrs))(*attrs))
        if not image:
            error = self.egl.eglGetError()
            LOG.error('DMA-BUF import width=%s height=%s stride=%s uid=%s attrs=%s',
                      frame.width, frame.height, frame.stride, os.getuid(), attrs)
            for plane in planes:
                LOG.error('DMA-BUF fd=%s offset=%s length=%s stat=%s info=%s',
                          plane.fd, plane.offset, plane.length, os.fstat(plane.fd),
                          Path('/proc/self/fdinfo/%s' % plane.fd).read_text())
            raise RuntimeError('The graphics driver could not import the camera image (%#x)' % error)
        texture = U()
        self.glGenTextures(1, C.byref(texture))
        self.glBindTexture(0x8D65, texture.value)
        for parameter, value in [(0x2801, 0x2601), (0x2800, 0x2601), (0x2802, 0x812F), (0x2803, 0x812F)]:
            self.glTexParameteri(0x8D65, parameter, value)
        self.image_target(0x8D65, image)
        error = self.glGetError()
        if error:
            self.glDeleteTextures(1, C.byref(texture))
            self.destroy_image(self.display, image)
            raise RuntimeError('The graphics driver could not bind the camera image (%#x)' % error)
        return image, texture


class Preview(Gtk.GLArea):
    def __init__(self, on_error):
        super().__init__()
        self.on_error = on_error
        self.gl = None
        self.program = None
        self.pending = None
        self.needs_clear = True
        self.jobs = []
        self.poll_source = 0
        self.frames_drawn = self.frames_skipped = 0
        self.set_allowed_apis(Gdk.GLAPI.GLES)
        self.set_required_version(3, 0)
        self.set_auto_render(False)
        self.set_hexpand(True)
        self.set_vexpand(True)
        self.connect('realize', self._realize)
        self.connect('unrealize', self._unrealize)
        self.connect('render', self._render)

    def _realize(self, *_):
        self.make_current()
        if self.get_error():
            self.on_error(str(self.get_error()))
            return
        try:
            self.gl = GL()
            self.program = self.gl.program()
        except Exception as error:
            self.on_error(str(error))

    def push(self, frame):
        if self.pending:
            self.frames_skipped += 1
            self.pending.release()
        self.pending = frame.retain()
        self.queue_render()

    def clear(self):
        self.needs_clear = True
        if self.pending:
            self.pending.release()
            self.pending = None
        self.queue_render()

    def _render(self, *_):
        if not self.gl:
            return True
        if self.pending is None and not self.needs_clear:
            return True
        self.needs_clear = False
        gl = self.gl
        scale = self.get_scale_factor()
        width, height = self.get_width() * scale, self.get_height() * scale
        gl.glViewport(0, 0, width, height)
        gl.glDisable(0x0BE2)
        gl.glDisable(0x0C11)
        gl.glDisable(0x0B71)
        gl.glDisable(0x0B44)
        gl.glClearColor(0, 0, 0, 1)
        gl.glClear(0x4000)
        frame, self.pending = self.pending, None
        if frame is None:
            return True
        image = texture = fence = None
        try:
            image, texture = gl.import_frame(frame)
            image_width, image_height = frame.width, frame.height
            if frame.rotation in (90, 270):
                image_width, image_height = image_height, image_width
            fit = min(width / image_width, height / image_height)
            draw_width, draw_height = int(image_width * fit), int(image_height * fit)
            gl.glViewport((width - draw_width) // 2, (height - draw_height) // 2, draw_width, draw_height)
            gl.glUseProgram(self.program)
            gl.glUniform1i(gl.glGetUniformLocation(self.program, b'image'), 0)
            gl.glUniform1i(gl.glGetUniformLocation(self.program, b'rotation'), frame.rotation)
            gl.glActiveTexture(0x84C0)
            gl.glBindTexture(0x8D65, texture.value)
            gl.glDrawArrays(0x0004, 0, 3)
            error = gl.glGetError()
            if error:
                raise RuntimeError('The GPU could not draw the preview (%#x)' % error)
            fence = gl.glFenceSync(0x9117, 0)
            if not fence:
                raise RuntimeError('The GPU did not provide a preview completion fence')
            gl.glFlush()
            self.jobs.append((fence, image, texture, frame))
            self.frames_drawn += 1
            if not self.poll_source:
                self.poll_source = GLib.timeout_add(1, self._poll)
        except Exception as error:
            # A failed draw must still finish before returning the input buffer.
            gl.glFinish()
            if fence:
                gl.glDeleteSync(fence)
            if texture:
                gl.glDeleteTextures(1, C.byref(texture))
            if image:
                gl.destroy_image(gl.display, image)
            frame.release()
            self.on_error(str(error))
        return True

    def _poll(self):
        self.make_current()
        if self.get_error() or not self.gl:
            self.poll_source = 0
            self.on_error('The graphics context was lost')
            return False
        pending = []
        failed = False
        for fence, image, texture, frame in self.jobs:
            result = self.gl.glClientWaitSync(fence, 0, 0)
            if result == 0x911B:
                pending.append((fence, image, texture, frame))
                continue
            if result == 0x911D:
                self.gl.glFinish()
                failed = True
            self.gl.glDeleteSync(fence)
            self.gl.glDeleteTextures(1, C.byref(texture))
            self.gl.destroy_image(self.gl.display, image)
            frame.release()
        self.jobs = pending
        if failed:
            self.on_error('The GPU could not complete a preview frame')
        if not pending:
            self.poll_source = 0
            return False
        return True

    def _unrealize(self, *_):
        self.make_current()
        self.clear()
        if self.poll_source:
            GLib.source_remove(self.poll_source)
            self.poll_source = 0
        if self.gl:
            self.gl.glFinish()
            for fence, image, texture, frame in self.jobs:
                self.gl.glDeleteSync(fence)
                self.gl.glDeleteTextures(1, C.byref(texture))
                self.gl.destroy_image(self.gl.display, image)
                frame.release()
            self.jobs.clear()
            if self.program:
                self.gl.glDeleteProgram(self.program)
        self.program = self.gl = None

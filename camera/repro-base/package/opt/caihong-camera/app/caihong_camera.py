#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A small camera application using standard libcamera controls and formats."""
import argparse
import json
import logging
import os
from pathlib import Path
import sys
import time
import threading

import gi
for name in ['Gtk', 'Gdk', 'Gsk']:
    gi.require_version(name, '4.0')
from gi.repository import Gtk, Gdk, Gio, GLib, Pango
import libcamera as lc
from camera_backend import Controller
from gpu_preview import Preview
from media_output import Recording, Photo, audio_sources
from sleep_control import SleepControl

LOG = logging.getLogger('camera')
VIDEO_SIZES = [(1280, 720), (1920, 1080), (3840, 2160)]
RESOLUTION_NAMES = ['720p · 30 fps', '1080p · 30 fps', '4K · 30 fps']


def controls_for(settings, camera):
    c = lc.controls
    values = {c.ExposureTimeMode: 0 if settings['auto_exposure'] else 1,
              c.AnalogueGainMode: 0 if settings['auto_gain'] else 1,
              c.ExposureTime: round(settings['exposure_ms'] * 1000),
              c.AnalogueGain: float(settings['gain']),
              c.AwbEnable: settings['auto_wb'],
              c.ColourGains: (float(settings['red']), float(settings['blue']))}
    if c.AfMode in camera.controls:
        values[c.AfMode] = 2 if settings['autofocus'] else 0
        if not settings['autofocus']:
            values[c.draft.FocusAbsolute] = round(settings['focus'])
    return {key: value for key, value in values.items() if key in camera.controls}


class CameraApplication(Gtk.Application):
    def __init__(self, options):
        super().__init__(application_id='org.caihong.Camera', flags=Gio.ApplicationFlags.NON_UNIQUE)
        self.options = options
        self.controller = None
        self.recorder = self.photo_output = None
        self.state = 'starting'
        self.closing = False
        self.sleep_control = None
        self.sleeping = False
        self.sleep_quiescing = False
        self.sleep_camera_id = None
        self.last_metadata = {}
        self.last_notice = ''
        self.last_capture = None
        self.sources = []
        self.test_directory = Path(options.test_directory) if options.test_directory else None
        self.settings_file = Path(GLib.get_user_config_dir()) / 'caihong-camera/settings.json'
        self.settings = dict(auto_exposure=True, auto_gain=True, auto_wb=True,
                             exposure_ms=10.0, gain=2.0, red=1.5, blue=2.2,
                             autofocus=True, focus=300.0, microphone=True, resolution=1)
        if not self.test_directory:
            try:
                saved = json.loads(self.settings_file.read_text())
                for key in self.settings:
                    if key in saved and isinstance(saved[key], type(self.settings[key])):
                        self.settings[key] = saved[key]
            except (OSError, ValueError):
                pass
        self.settings['resolution'] = max(0, min(2, self.settings['resolution']))
        for key, low, high in [('exposure_ms', .05, 33.3), ('gain', 1., 16.),
                               ('red', .6, 5.), ('blue', .6, 5.), ('focus', 0., 1023.)]:
            self.settings[key] = max(low, min(high, self.settings[key]))
        self.available = []
        self.selected_camera = 0
        self.updating_choices = False
        self.trace = []
        self.offscreen = bool(options.offscreen and self.test_directory)
        self.register(None)

    def do_activate(self):
        if hasattr(self, 'window'):
            self.window.present()
            return
        Gtk.Settings.get_default().set_property('gtk-application-prefer-dark-theme', True)
        self.window = Gtk.ApplicationWindow(application=self, title='Camera')
        self.window.set_default_size(self.options.width, self.options.height)
        self.window.connect('close-request', self.close_requested)
        css = Gtk.CssProvider()
        css.load_from_data(b'''
            window.camera, .camera-content { background: #17191c; color: #f5f5f5; }
            .camera headerbar { background: #24272b; color: #f5f5f5; }
            .camera button, .camera dropdown { min-height: 38px; font-size: 14px; }
            .camera .capture-actions button { min-height: 50px; min-width: 128px; font-size: 16px; }
            .camera .capture-status { font-size: 14px; padding: 8px 12px; }
            .camera .capture-error { color: #ffb4a9; }
            .camera .recording { background: #a51d2d; color: white; }
            .camera .controls { padding: 12px 18px 18px; }
        ''')
        Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), css, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
        self.window.add_css_class('camera')
        self.root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.root.add_css_class('camera-content')
        self.window.set_child(self.root)
        header = Gtk.HeaderBar()
        header.set_title_widget(Gtk.Label(label='Camera'))
        self.camera_model = Gtk.StringList.new(['Rear camera', 'Front camera'])
        self.camera_choice = Gtk.DropDown(model=self.camera_model)
        self.camera_choice.set_tooltip_text('Choose camera')
        self.camera_choice.connect('notify::selected', self.camera_changed)
        header.pack_start(self.camera_choice)
        settings_button = Gtk.Button(icon_name='emblem-system-symbolic', tooltip_text='Camera settings')
        settings_button.connect('clicked', self.show_settings)
        header.pack_end(settings_button)
        gallery = Gtk.Button(icon_name='folder-pictures-symbolic', tooltip_text='Open saved captures')
        gallery.connect('clicked', self.open_capture)
        header.pack_end(gallery)
        self.root.append(header)
        if self.options.ui_preview:
            self.preview = Gtk.Picture.new_for_filename(self.options.ui_preview)
            self.preview.set_content_fit(Gtk.ContentFit.CONTAIN)
            self.preview.set_hexpand(True)
            self.preview.set_vexpand(True)
        else:
            self.preview = Preview(self.failed)
        self.root.append(self.preview)
        controls = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        controls.add_css_class('controls')
        self.root.append(controls)
        self.status = Gtk.Label(label='Starting camera…', wrap=True)
        self.status.add_css_class('capture-status')
        controls.append(self.status)
        selectors = Gtk.Box(spacing=12, halign=Gtk.Align.CENTER)
        selectors.append(Gtk.Label(label='Video'))
        self.resolution_model = Gtk.StringList.new(RESOLUTION_NAMES)
        self.resolution = Gtk.DropDown(model=self.resolution_model)
        self.resolution.set_selected(self.settings['resolution'])
        self.resolution.connect('notify::selected', self.resolution_changed)
        selectors.append(self.resolution)
        controls.append(selectors)
        actions = Gtk.Box(spacing=12, halign=Gtk.Align.CENTER)
        actions.add_css_class('capture-actions')
        self.photo_button = Gtk.Button(label='Take photo')
        self.photo_button.add_css_class('suggested-action')
        self.photo_button.connect('clicked', lambda *_: self.take_photo())
        self.record_button = Gtk.Button(label='Record video')
        self.record_button.connect('clicked', lambda *_: self.toggle_recording())
        actions.append(self.photo_button)
        actions.append(self.record_button)
        controls.append(actions)
        self.retry = Gtk.Button(label='Try again', halign=Gtk.Align.CENTER)
        self.retry.connect('clicked', self.retry_camera)
        self.retry.set_visible(False)
        controls.append(self.retry)
        self.window.present()
        if not self.options.ui_preview:
            self.sleep_control = SleepControl(self.prepare_for_sleep)
        GLib.timeout_add(250, self.refresh_status)
        if self.options.ui_preview:
            self.state = 'image-preview'
            self.status.set_label('Preview image')
            self.photo_button.set_sensitive(False)
            self.record_button.set_sensitive(False)
            self.sources = []
        else:
            GLib.idle_add(self.initialize_camera)
        if self.options.screenshot:
            GLib.timeout_add(1000, self.save_screenshot)

    def initialize_camera(self):
        if self.controller is not None or self.closing or self.sleeping or self.sleep_quiescing:
            return False
        if self.sleep_control:
            self.sleep_control.arm()
        try:
            self.controller = Controller(self.frame_ready, self.failed)
            self.available = sorted(self.controller.cameras,
                key=lambda camera: (camera.properties.get(lc.properties.Location, 2) != 1, camera.id))
            if not self.available:
                raise RuntimeError('No camera is available')
            self.updating_choices = True
            self.camera_model.splice(0, self.camera_model.get_n_items(), [self.camera_label(camera) for camera in self.available])
            index = next((i for i, camera in enumerate(self.available)
                          if camera.id == self.sleep_camera_id), 0)
            self.sleep_camera_id = None
            self.selected_camera = index
            self.camera_choice.set_selected(index)
            self.update_resolution_choices()
            self.updating_choices = False
            self.start_preview()
            # Audio discovery may wait on an unavailable sound service. It must
            # never block camera startup or the GTK event loop.
            threading.Thread(target=self.discover_audio, daemon=True,
                             name='camera-audio-discovery').start()
        except Exception as error:
            self.failed(str(error))
        return False

    def prepare_for_sleep(self, preparing):
        if (self.closing or (preparing and self.sleeping) or
                (not preparing and not self.sleeping and not self.sleep_quiescing)):
            return
        self.trace.append(dict(event='sleep-prepare' if preparing else 'sleep-resume',
                               time=time.monotonic()))
        self.sleeping = preparing
        if not preparing:
            if not self.sleep_quiescing:
                self.resume_camera()
            return
        self.sleep_quiescing = True
        self.sleep_camera_id = self.camera.id if self.camera else None
        self.preview.clear()
        if self.recorder and self.recorder.accepting:
            self.recorder.stop()
        self.set_state('sleeping')
        if self.controller:
            previous, self.controller = self.controller, None
            self.available = []
            previous.close(self.sleep_quiesced)
        else:
            self.sleep_quiesced()

    def sleep_quiesced(self):
        self.sleep_quiescing = False
        if self.sleep_control:
            self.sleep_control.quiesced()
        self.trace.append(dict(event='sleep-quiesced', time=time.monotonic()))
        LOG.info('Capture closed before system sleep')
        if not self.sleeping and not self.closing:
            GLib.idle_add(self.resume_camera)
        return False

    def resume_camera(self):
        if self.closing or self.sleeping or self.sleep_quiescing:
            return False
        if self.controller is None:
            self.initialize_camera()
        elif not self.available:
            self.retry_camera()
        else:
            self.start_preview()
        return False

    def retry_camera(self, *_):
        if self.closing or self.state == 'starting':
            return
        if self.available:
            self.start_preview()
            return
        # Discovery may have run while another process owned the media device.
        # Drop the old manager and its event watch before rescanning devices.
        previous, self.controller = self.controller, None
        self.available = []
        self.set_state('starting')
        if previous:
            previous.close(self.initialize_camera)
        else:
            GLib.idle_add(self.initialize_camera)

    def discover_audio(self):
        try:
            sources = audio_sources()
        except Exception:
            LOG.exception('Microphone discovery failed')
            sources = []
        def completed():
            if not self.closing:
                self.sources = sources
            return False
        GLib.idle_add(completed)

    @staticmethod
    def camera_label(camera):
        location = camera.properties.get(lc.properties.Location, 2)
        return {0: 'Front camera', 1: 'Rear camera'}.get(location, str(camera.properties.get(lc.properties.Model, 'Camera')))

    @property
    def camera(self):
        return self.available[self.selected_camera] if self.available else None

    def update_resolution_choices(self):
        count = 2 if self.camera and self.camera.properties.get(lc.properties.Location, 2) == 0 else 3
        previous_update, self.updating_choices = self.updating_choices, True
        current = min(self.resolution.get_selected(), count - 1)
        self.resolution_model.splice(0, self.resolution_model.get_n_items(), RESOLUTION_NAMES[:count])
        self.resolution.set_selected(current)
        self.settings['resolution'] = current
        self.updating_choices = previous_update

    def camera_changed(self, *_):
        index = self.camera_choice.get_selected()
        if self.updating_choices or not self.controller or index >= len(self.available) or self.state not in ('preview', 'starting', 'error'):
            return
        self.selected_camera = index
        self.update_resolution_choices()
        self.start_preview()

    def resolution_changed(self, *_):
        if self.updating_choices:
            return
        index = self.resolution.get_selected()
        if index >= len(VIDEO_SIZES):
            return
        self.settings['resolution'] = index
        self.persist()
        if self.controller and self.state in ('preview', 'starting'):
            self.start_preview()

    def persist(self):
        if self.test_directory:
            return
        try:
            self.settings_file.parent.mkdir(parents=True, exist_ok=True)
            temporary = self.settings_file.with_suffix('.tmp')
            temporary.write_text(json.dumps(self.settings, indent=2) + '\n')
            temporary.replace(self.settings_file)
        except OSError:
            LOG.exception('Could not save camera preferences')

    def set_state(self, state):
        self.state = state
        busy = state not in ('preview', 'error', 'image-preview')
        self.camera_choice.set_sensitive(not busy)
        self.resolution.set_sensitive(not busy)
        self.photo_button.set_sensitive(state == 'preview')
        self.record_button.set_sensitive(state in ('preview', 'recording'))
        self.record_button.set_label('Stop recording' if state == 'recording' else 'Record video')
        if state == 'recording':
            self.record_button.add_css_class('recording')
        else:
            self.record_button.remove_css_class('recording')
        self.retry.set_visible(state == 'error')
        self.status.remove_css_class('capture-error')
        self.trace.append(dict(event='state', state=state, time=time.monotonic()))
        self.refresh_status()

    def start_preview(self):
        if not self.controller or not self.camera or self.closing or self.sleeping or self.sleep_quiescing:
            return False
        if self.sleep_control:
            self.sleep_control.arm()
        self.preview.clear()
        self.set_state('starting')
        size = VIDEO_SIZES[self.settings['resolution']]
        self.controller.open(self.camera, lc.StreamRole.Viewfinder, size,
                             controls_for(self.settings, self.camera),
                             lambda _: self.set_state('preview'))
        return False

    def frame_ready(self, frame):
        self.last_metadata = frame.metadata
        if self.offscreen:
            self.root.allocate(self.options.width, self.options.height, -1, None)
        if self.state in ('preview', 'starting-recording', 'recording', 'saving-video'):
            self.preview.push(frame)
            if self.offscreen:
                self.preview.make_current()
                self.preview.attach_buffers()
                self.preview._render()
        if self.state == 'starting-recording':
            directory = self.output_directory(False)
            source = self.sources[0][0] if self.sources and self.settings['microphone'] else None
            self.recorder = Recording(frame, directory, self.video_saved, self.failed, audio_source=source)
            self.set_state('recording')
        elif self.state == 'recording' and self.recorder:
            self.recorder.push(frame)
        elif self.state == 'taking-photo' and frame.session.frame_count >= 45:
            self.photo_output = Photo(frame, self.output_directory(True), self.photo_saved, self.failed)
            self.set_state('saving-photo')
            self.controller.stop(release=False)

    def output_directory(self, photo):
        if self.test_directory:
            return self.test_directory / ('photos' if photo else 'videos')
        kind = GLib.UserDirectory.DIRECTORY_PICTURES if photo else GLib.UserDirectory.DIRECTORY_VIDEOS
        path = GLib.get_user_special_dir(kind)
        return Path(path or str(Path.home() / ('Pictures' if photo else 'Videos')))

    def take_photo(self):
        if self.state != 'preview':
            return
        self.preview.clear()
        self.set_state('taking-photo')
        self.controller.open(self.camera, lc.StreamRole.StillCapture, None,
                             controls_for(self.settings, self.camera))

    def toggle_recording(self):
        if self.state == 'recording':
            self.set_state('saving-video')
            self.recorder.stop()
        elif self.state == 'preview':
            self.preview.clear()
            self.set_state('starting-recording')
            self.controller.open(self.camera, lc.StreamRole.VideoRecording,
                                 VIDEO_SIZES[self.settings['resolution']], controls_for(self.settings, self.camera))

    def photo_saved(self, path):
        self.photo_output = None
        self.last_capture = path
        self.last_notice = 'Photo saved: ' + path.name
        if not self.closing:
            self.start_preview()
        else:
            self.finish_close()

    def video_saved(self, path):
        self.recorder = None
        self.last_capture = path
        self.last_notice = 'Video saved: ' + path.name
        if not self.closing:
            self.start_preview()
        else:
            self.finish_close()

    def refresh_status(self):
        if not hasattr(self, 'status') or self.state == 'error':
            return True
        text = {'starting': 'Starting camera…', 'taking-photo': 'Taking a full-resolution photo…',
                'saving-photo': 'Saving photo…', 'starting-recording': 'Starting recording…',
                'saving-video': 'Saving video…', 'image-preview': 'Preview image',
                'sleeping': 'Camera paused for sleep'}.get(self.state)
        if text is None:
            session = self.controller.session if self.controller else None
            fps = f'{session.fps:.0f} fps' if session and session.frame_count > 5 else ''
            if self.state == 'recording' and self.recorder:
                seconds = max(0, ((self.recorder.last_timestamp or self.recorder.base_time) - self.recorder.base_time) // 10**9)
                text = f'Recording · {seconds // 60:02d}:{seconds % 60:02d} · {fps}'
                if not self.recorder.audio_source:
                    text += ' · No audio'
            elif self.last_notice:
                text = self.last_notice
            else:
                exposure = self.last_metadata.get(lc.controls.ExposureTime, 0)
                gain = self.last_metadata.get(lc.controls.AnalogueGain, 1.)
                detail = f'1/{round(1e6 / exposure)} s · {gain:.1f}× gain' if exposure > 0 else ''
                text = ' · '.join(x for x in (fps, detail) if x)
        self.status.set_label(text or 'Camera ready')
        return True

    def failed(self, detail):
        LOG.error('Camera: %s', detail)
        self.preview.clear() if hasattr(self.preview, 'clear') else None
        output = self.recorder or self.photo_output
        self.recorder = self.photo_output = None
        if output and not output.finished:
            output.finished = True
            output.shutdown()
        if self.controller:
            self.controller.stop(self.sleep_quiesced if self.sleep_quiescing else None)
        self.set_state('error')
        self.status.add_css_class('capture-error')
        self.status.set_label('Camera unavailable. Close other camera apps, then try again.')
        self.trace.append(dict(event='error', detail=detail, time=time.monotonic()))
        if self.closing:
            self.finish_close()

    def open_capture(self, *_):
        path = self.last_capture or self.output_directory(True)
        (Path(path).parent if self.last_capture else Path(path)).mkdir(parents=True, exist_ok=True)
        Gio.AppInfo.launch_default_for_uri(Path(path).as_uri(), None)

    def show_settings(self, *_):
        dialog = Gtk.Window(title='Camera settings', transient_for=self.window, modal=True)
        dialog.set_default_size(480, 600)
        outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=18)
        for side in ('top', 'bottom', 'start', 'end'):
            getattr(outer, 'set_margin_' + side)(20)
        scroll = Gtk.ScrolledWindow()
        scroll.set_child(outer)
        dialog.set_child(scroll)
        def switch(title, key, active_override=None):
            row = Gtk.Box(spacing=12)
            label = Gtk.Label(label=title, xalign=0, hexpand=True)
            toggle = Gtk.Switch(active=self.settings[key] if active_override is None else active_override, valign=Gtk.Align.CENTER)
            row.append(label); row.append(toggle); outer.append(row)
            def changed(*_):
                self.settings[key] = toggle.get_active(); self.settings_changed()
            toggle.connect('notify::active', changed)
            return toggle
        def spin(title, key, low, high, step):
            row = Gtk.Box(spacing=12)
            row.append(Gtk.Label(label=title, xalign=0, hexpand=True))
            value = Gtk.SpinButton.new_with_range(low, high, step)
            value.set_digits(2 if step < 1 else 0)
            value.set_value(self.settings[key])
            row.append(value); outer.append(row)
            def changed(*_):
                self.settings[key] = value.get_value(); self.settings_changed()
            value.connect('value-changed', changed)
            return value
        auto_exp = switch('Automatic exposure', 'auto_exposure')
        exposure = spin('Exposure time (ms)', 'exposure_ms', .05, 33.3, .1)
        auto_gain = switch('Automatic gain', 'auto_gain')
        gain = spin('Analogue gain', 'gain', 1., 16., .25)
        auto_wb = switch('Automatic white balance', 'auto_wb')
        red = spin('Red gain', 'red', .6, 5., .05)
        blue = spin('Blue gain', 'blue', .6, 5., .05)
        def sensitivities(*_):
            exposure.set_sensitive(not auto_exp.get_active()); gain.set_sensitive(not auto_gain.get_active())
            red.set_sensitive(not auto_wb.get_active()); blue.set_sensitive(not auto_wb.get_active())
        for toggle in (auto_exp, auto_gain, auto_wb):
            toggle.connect('notify::active', sensitivities)
        sensitivities()
        if self.camera and lc.controls.AfMode in self.camera.controls:
            autofocus = switch('Autofocus', 'autofocus')
            focus = spin('Focus position', 'focus', 0., 1023., 1.)
            focus.set_sensitive(not autofocus.get_active())
            autofocus.connect('notify::active', lambda *_: focus.set_sensitive(not autofocus.get_active()))
        else:
            outer.append(Gtk.Label(label='This camera has fixed focus.', xalign=0))
        microphone = switch('Record microphone audio', 'microphone', bool(self.sources) and self.settings['microphone'])
        microphone.set_sensitive(bool(self.sources))
        if not self.sources:
            outer.append(Gtk.Label(label='No microphone is available. Video will be recorded without audio.', wrap=True, xalign=0))
        close = Gtk.Button(label='Done', halign=Gtk.Align.END)
        close.connect('clicked', lambda *_: dialog.destroy())
        outer.append(close)
        dialog.present()

    def settings_changed(self):
        self.persist()
        if self.controller and self.camera:
            self.controller.set_controls(controls_for(self.settings, self.camera))

    def close_requested(self, *_):
        self.closing = True
        self.preview.clear() if hasattr(self.preview, 'clear') else None
        if self.recorder:
            if self.recorder.accepting:
                self.set_state('saving-video')
                self.recorder.stop()
        elif self.photo_output:
            pass
        else:
            self.finish_close()
        return True

    def finish_close(self):
        def closed():
            if self.sleep_control:
                self.sleep_control.close()
            self.persist()
            if self.test_directory:
                self.test_directory.mkdir(parents=True, exist_ok=True)
                (self.test_directory / 'ui-trace.json').write_text(json.dumps(self.trace, indent=2) + '\n')
            self.window.destroy()
            self.quit()
        if self.controller:
            self.controller.stop(closed)
        else:
            closed()
        return False

    def save_screenshot(self):
        # Developer-only render QA, including while the owner’s screen is locked.
        import ctypes as C
        self.root.allocate(self.options.width, self.options.height, -1, None)
        snapshot = Gtk.Snapshot()
        self.window.snapshot_child(self.root, snapshot)
        gtk, gobj = C.CDLL('libgtk-4.so.1'), C.CDLL('libgobject-2.0.so.0')
        gtk.gtk_snapshot_to_node.argtypes = [C.c_void_p]; gtk.gtk_snapshot_to_node.restype = C.c_void_p
        gtk.gsk_renderer_render_texture.argtypes = [C.c_void_p, C.c_void_p, C.c_void_p]; gtk.gsk_renderer_render_texture.restype = C.c_void_p
        gtk.gdk_texture_save_to_png.argtypes = [C.c_void_p, C.c_char_p]; gtk.gdk_texture_save_to_png.restype = C.c_int
        gtk.gsk_render_node_unref.argtypes = [C.c_void_p]; gobj.g_object_unref.argtypes = [C.c_void_p]
        node = gtk.gtk_snapshot_to_node(hash(snapshot))
        if not node:
            LOG.error('The UI snapshot is empty')
        else:
            texture = gtk.gsk_renderer_render_texture(hash(self.window.get_renderer()), node, None)
            if texture:
                gtk.gdk_texture_save_to_png(texture, str(self.options.screenshot).encode())
                gobj.g_object_unref(texture)
            gtk.gsk_render_node_unref(node)
        if self.options.ui_preview:
            self.close_requested()
        return False


def main():
    parser = argparse.ArgumentParser(description='Camera')
    parser.add_argument('--test-directory', help=argparse.SUPPRESS)
    parser.add_argument('--offscreen', action='store_true', help=argparse.SUPPRESS)
    parser.add_argument('--ui-preview', help=argparse.SUPPRESS)
    parser.add_argument('--screenshot', help=argparse.SUPPRESS)
    parser.add_argument('--width', type=int, default=1100, help=argparse.SUPPRESS)
    parser.add_argument('--height', type=int, default=760, help=argparse.SUPPRESS)
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format='%(levelname)s %(name)s: %(message)s')
    app = CameraApplication(args)
    return app.run([])


if __name__ == '__main__':
    raise SystemExit(main())

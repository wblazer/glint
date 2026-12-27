#include "app.hpp"
#include <fcntl.h>
#include <gst/app/gstappsrc.h>
#include <gst/pbutils/pbutils.h>
#include <pulse/glib-mainloop.h>
#include <pulse/pulseaudio.h>

namespace {
struct Pipeline {
    GstElement *bin{}, *video{};
    guint watch{};
    int w{}, h{}, fd = -1;
    string temporary;
} media;

void sources(pa_context *, const pa_source_info *info, int, void *) {
    if (!info) return;
    bool monitor = info->monitor_of_sink != PA_INVALID_INDEX;
    auto &list = monitor ? app.monitors : app.mics;
    string label = info->description ? info->description : info->name;
    if (monitor && label.starts_with("Monitor of ")) label.erase(0, 11);
    list.push_back({info->name, label});
    s.has_mic = !app.mics.empty();
    if (s.phase == SETUP && s.mode == AUDIO && s.has_mic && s.mic < 0 && s.sound < 0) s.mic = 0;
    refresh_panel();
}

bool verify() {
    auto reader = gst_discoverer_new(5 * GST_SECOND, nullptr);
    if (!reader) return false;
    auto uri = g_filename_to_uri(media.temporary.c_str(), nullptr, nullptr);
    auto info = gst_discoverer_discover_uri(reader, uri, nullptr);
    g_free(uri);
    g_object_unref(reader);
    if (!info) return false;
    auto a = gst_discoverer_info_get_audio_streams(info);
    auto v = gst_discoverer_info_get_video_streams(info);
    auto duration = gst_discoverer_info_get_duration(info);
    bool valid = duration != GST_CLOCK_TIME_NONE && duration > 0 && bool(v) == (s.mode != AUDIO) &&
                 bool(a) == (s.mic >= 0 || s.sound >= 0);
    gst_discoverer_stream_info_list_free(a);
    gst_discoverer_stream_info_list_free(v);
    gst_discoverer_info_unref(info);
    return valid;
}

bool publish() {
    auto dt = g_date_time_new_now_local();
    auto stamp = g_date_time_format(dt, "%Y-%m-%d %H.%M.%S");
    string base = app.directory + "/Glint " + stamp;
    g_free(stamp);
    g_date_time_unref(dt);
    for (int i = 0; i < 100; ++i) {
        auto file = base + (i ? " (" + std::to_string(i) + ")" : "") + (s.mode == AUDIO ? ".m4a" : ".mp4");
        if (renameat2(AT_FDCWD, media.temporary.c_str(), AT_FDCWD, file.c_str(), RENAME_NOREPLACE) == 0) {
            media.temporary.clear();
            app.file = file;
            return true;
        }
        if (errno != EEXIST) return false;
    }
    return false;
}

gboolean message(GstBus *, GstMessage *msg, gpointer) {
    switch (GST_MESSAGE_TYPE(msg)) {
    case GST_MESSAGE_ERROR: {
        GError *error;
        gst_message_parse_error(msg, &error, nullptr);
        g_printerr("Glint: %s\n", error->message);
        g_error_free(error);
        fail("Recording failed · check devices and disk");
        return G_SOURCE_REMOVE;
    }
    case GST_MESSAGE_EOS:
        gst_element_set_state(media.bin, GST_STATE_NULL);
        if (s.phase != SAVING || fsync(media.fd) != 0 || !verify() || !publish()) {
            fail("Couldn’t finish the file");
            return G_SOURCE_REMOVE;
        }
        release_media();
        handoff();
        send_event(COMPLETE);
        return G_SOURCE_REMOVE;
    case GST_MESSAGE_STATE_CHANGED:
        if (GST_MESSAGE_SRC(msg) == GST_OBJECT(media.bin) && s.phase == STARTING) {
            GstState state;
            gst_message_parse_state_changed(msg, nullptr, &state, nullptr);
            if (state == GST_STATE_PLAYING) send_event(READY);
        }
        break;
    case GST_MESSAGE_ELEMENT: {
        auto st = gst_message_get_structure(msg);
        if (!st || !gst_structure_has_name(st, "level")) break;
        auto peak = gst_structure_get_value(st, "peak");
        if (!peak) break;
        auto channels = static_cast<GValueArray *>(g_value_get_boxed(peak));
        double db = -80;
        for (guint i = 0; i < channels->n_values; ++i)
            db = std::max(db, g_value_get_double(channels->values + i));
        if (db > -60) app.silent_since = now();
        auto &l = app.levels;
        std::move(l.begin() + 1, l.end(), l.begin());
        l.back() = std::clamp((db + 54) / 54, 0., 1.);
        break;
    }
    default:
        break;
    }
    return G_SOURCE_CONTINUE;
}
}

void devices() {
    auto main = pa_glib_mainloop_new(nullptr);
    auto context = pa_context_new(pa_glib_mainloop_get_api(main), "Glint");
    pa_context_set_state_callback(
        context,
        [](pa_context *c, void *) {
            if (pa_context_get_state(c) == PA_CONTEXT_READY) {
                if (auto op = pa_context_get_source_info_list(c, sources, nullptr)) pa_operation_unref(op);
            }
        },
        nullptr);
    pa_context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr);
}

void start_media(int w, int h) {
    gst_init(nullptr, nullptr);
    if (g_mkdir_with_parents(app.directory.c_str(), 0700)) return fail("Can’t create the output folder");
    media.temporary = app.directory + "/.glint-XXXXXX";
    media.fd = g_mkstemp_full(media.temporary.data(), O_RDWR | O_CLOEXEC, 0600);
    if (media.fd < 0) {
        media.temporary.clear();
        return fail("Can’t write to this folder");
    }
    media.w = w;
    media.h = h;
    string spec = "mp4mux name=mux ! fdsink name=file sync=false ";
    if (w) {
        spec += "appsrc name=video is-live=true do-timestamp=true format=time max-buffers=2 "
                "max-bytes=0 leaky-type=downstream ! videoconvert n-threads=3 ! video/x-raw,format=I420 "
                "! x264enc speed-preset=veryfast tune=zerolatency pass=qual quantizer=20 key-int-max=60 "
                "! video/x-h264,profile=high ! queue ! mux.video_0 ";
    }
    if (s.mic >= 0 || s.sound >= 0) {
        spec += "audiomixer name=mix ! audioconvert ! audio/x-raw,format=F32LE,channels=2,rate=48000 "
                "! level interval=50000000 ! avenc_aac bitrate=192000 ! queue ! mux.audio_0 ";
        for (string name : {"mic", "system"}) {
            if ((name == "mic" ? s.mic : s.sound) < 0) continue;
            spec += "pulsesrc name=" + name +
                    " client-name=Glint provide-clock=false "
                    "! queue ! audioconvert ! audioresample ! audio/x-raw,rate=48000,channels=2 ! mix. ";
        }
    }
    GError *error = nullptr;
    media.bin = gst_parse_launch(spec.c_str(), &error);
    if (error || !media.bin) {
        if (error) g_printerr("Glint: %s\n", error->message);
        g_clear_error(&error);
        return fail("Missing media encoder");
    }
    auto get = [](const char *name) { return gst_bin_get_by_name(GST_BIN(media.bin), name); };
    auto file = get("file");
    g_object_set(file, "fd", media.fd, nullptr);
    gst_object_unref(file);
    if (w) {
        media.video = get("video");
        auto caps =
            gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "BGRx", "width", G_TYPE_INT, w,
                                "height", G_TYPE_INT, h, "framerate", GST_TYPE_FRACTION, 30, 1, nullptr);
        gst_app_src_set_caps(GST_APP_SRC(media.video), caps);
        gst_caps_unref(caps);
    }
    auto device = [&](const char *name, int index, const auto &list) {
        if (index < 0) return;
        auto src = get(name);
        g_object_set(src, "device", list.at(index).name.c_str(), nullptr);
        gst_object_unref(src);
    };
    device("mic", s.mic, app.mics);
    device("system", s.sound, app.monitors);
    auto bus = gst_element_get_bus(media.bin);
    media.watch = gst_bus_add_watch(bus, message, nullptr);
    gst_object_unref(bus);
    if (gst_element_set_state(media.bin, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE)
        fail("Couldn’t start the encoder");
}

void push_video(const unsigned char *pixels, int stride) {
    auto buffer = gst_buffer_new_allocate(nullptr, size_t(stride) * media.h, nullptr);
    GstMapInfo map;
    gst_buffer_map(buffer, &map, GST_MAP_WRITE);
    memcpy(map.data, pixels, map.size);
    if (s.board || (s.mode == WINDOW && !app.strokes.empty())) {
        auto surface =
            cairo_image_surface_create_for_data(map.data, CAIRO_FORMAT_RGB24, media.w, media.h, stride);
        auto cr = cairo_create(surface);
        draw_ink(cr, media.w, media.h);
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
    }
    gst_buffer_unmap(buffer, &map);
    GST_BUFFER_DURATION(buffer) = GST_SECOND / 30;
    if (gst_app_src_push_buffer(GST_APP_SRC(media.video), buffer) != GST_FLOW_OK)
        fail("Video encoder stopped");
}

void finish_media() {
    if (!media.bin || !gst_element_send_event(media.bin, gst_event_new_eos()))
        fail("Stopped before recording started");
}

void release_media() {
    if (media.watch) g_source_remove(media.watch);
    if (media.bin) {
        gst_element_set_state(media.bin, GST_STATE_NULL);
        gst_object_unref(media.bin);
    }
    if (media.video) gst_object_unref(media.video);
    if (media.fd >= 0) close(media.fd);
    if (!media.temporary.empty()) {
        if ((s.phase == LIVE || s.phase == SAVING) &&
            g_file_test(media.temporary.c_str(), G_FILE_TEST_IS_REGULAR)) {
            auto recovery = app.directory + "/Unfinished " +
                            media.temporary.substr(media.temporary.size() - 6) +
                            (s.mode == AUDIO ? ".m4a.partial" : ".mp4.partial");
            renameat2(AT_FDCWD, media.temporary.c_str(), AT_FDCWD, recovery.c_str(), RENAME_NOREPLACE);
        } else
            unlink(media.temporary.c_str());
    }
    media = {};
}

void handoff() {
    app.copied = false;
    auto uri = g_filename_to_uri(app.file.c_str(), nullptr, nullptr);
    if (!uri) return;
    auto copy = g_subprocess_new(G_SUBPROCESS_FLAGS_STDIN_PIPE, nullptr, "wl-copy", "--type", "text/uri-list",
                                 nullptr);
    if (copy) {
        string data = string(uri) + "\r\n";
        app.copied = g_subprocess_communicate_utf8(copy, data.c_str(), nullptr, nullptr, nullptr, nullptr) &&
                     g_subprocess_get_successful(copy);
        g_object_unref(copy);
    }
    g_free(uri);
}

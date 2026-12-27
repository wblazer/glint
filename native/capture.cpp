#include "app.hpp"
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <json-glib/json-glib.h>
#include "ext-image-capture-source.h"
#include "ext-image-copy-capture.h"

namespace {
using Session = ext_image_copy_capture_session_v1;
using Frame = ext_image_copy_capture_frame_v1;
wl_shm *shm;
ext_output_image_capture_source_manager_v1 *screens;
ext_foreign_toplevel_image_capture_source_manager_v1 *windows;
ext_image_copy_capture_manager_v1 *copies;
struct Capture {
    Session *session{};
    Frame *frame{};
    wl_buffer *buffer{};
    int w{}, h{};
    glint_Crop crop{};
    uint32_t format = UINT32_MAX, transform{};
    unsigned char *data{};
    bool ready{}, started{};
    guint timer{};
    vector<unsigned char> latest;
} cap;

const ext_foreign_toplevel_handle_v1_listener window_listener = {
    [](void *p, Handle *handle) {
        auto &w = *static_cast<Window *>(p);
        w.handle = nullptr;
        ext_foreign_toplevel_handle_v1_destroy(handle);
        if (target() == &w) {
            if (s.phase == LIVE) {
                app.stop_reason = "Window closed";
                send_event(FINISH);
            } else if (s.phase == SETUP)
                s.target = -1;
        }
    },
    [](void *, Handle *) {},
    [](void *p, Handle *, const char *title) { static_cast<Window *>(p)->title = title; },
    [](void *p, Handle *, const char *id) { static_cast<Window *>(p)->app = id; },
    [](void *p, Handle *, const char *id) { static_cast<Window *>(p)->id = id; },
};
const ext_foreign_toplevel_list_v1_listener list_listener = {
    [](void *, ext_foreign_toplevel_list_v1 *, Handle *handle) {
        auto &w = app.windows.emplace_back(Window{handle});
        ext_foreign_toplevel_handle_v1_add_listener(handle, &window_listener, &w);
    },
    [](void *, ext_foreign_toplevel_list_v1 *) {},
};
const wl_registry_listener registry_listener = {
    [](void *, wl_registry *r, uint32_t id, const char *name, uint32_t) {
        auto bind = [&](auto &object, const wl_interface &iface) {
            if (!strcmp(iface.name, name))
                object = static_cast<std::remove_reference_t<decltype(object)>>(
                    wl_registry_bind(r, id, &iface, 1));
        };
        bind(shm, wl_shm_interface);
        bind(copies, ext_image_copy_capture_manager_v1_interface);
        bind(screens, ext_output_image_capture_source_manager_v1_interface);
        bind(windows, ext_foreign_toplevel_image_capture_source_manager_v1_interface);
        ext_foreign_toplevel_list_v1 *list = nullptr;
        bind(list, ext_foreign_toplevel_list_v1_interface);
        if (list) ext_foreign_toplevel_list_v1_add_listener(list, &list_listener, nullptr);
    },
    [](void *, wl_registry *, uint32_t) {},
};

void geometry(const char *line) {
    JsonParser *parser = json_parser_new();
    if (json_parser_load_from_data(parser, line, -1, nullptr)) {
        auto obj = json_node_get_object(json_parser_get_root(parser));
        auto list = json_object_has_member(obj, "data") ? json_object_get_array_member(obj, "data") : nullptr;
        if (list) {
            for (guint i = 0; i < json_array_get_length(list); ++i) {
                auto item = json_array_get_object_element(list, i);
                auto num = [&](const char *k) { return int(json_object_get_int_member(item, k)); };
                Box b = {num("x"), num("y"), num("w"), num("h")};
                if (num("pid") == getpid()) {
                    app.panel_box = b;
                    if (!app.picked_output && s.phase == SETUP)
                        for (size_t j = 0; j < app.canvases.size(); ++j)
                            if (contains(app.canvases[j].box, b.x + b.width / 2, b.y)) app.output = int(j);
                }
                auto id = json_object_get_string_member(item, "id");
                for (auto &w : app.windows)
                    if (id && w.id == id) {
                        w.box = b;
                        w.visible = json_object_get_boolean_member(item, "visible");
                    }
            }
            update_canvases();
        }
    }
    g_object_unref(parser);
}

void track() {
    const char *path = g_getenv("UMBRIEL_SOCKET");
    auto display = g_getenv("WAYLAND_DISPLAY");
    string fallback =
        string(g_get_user_runtime_dir()) + "/umbriel-" + (display ? display : "wayland-0") + ".sock";
    sockaddr_un addr{.sun_family = AF_UNIX};
    g_strlcpy(addr.sun_path, path ? path : fallback.c_str(), sizeof(addr.sun_path));
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    constexpr char request[] = "{\"cmd\":\"subscribe\",\"events\":[\"windows\"]}\n";
    if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) ||
        send(fd, request, sizeof(request) - 1, MSG_NOSIGNAL) != sizeof(request) - 1) {
        close(fd);
        return;
    }
    app.tracking = true;
    auto ch = g_io_channel_unix_new(fd);
    g_io_channel_set_close_on_unref(ch, true);
    g_io_channel_set_flags(ch, G_IO_FLAG_NONBLOCK, nullptr);
    g_io_add_watch(
        ch, GIOCondition(G_IO_IN | G_IO_HUP | G_IO_ERR),
        [](GIOChannel *c, GIOCondition, gpointer) -> gboolean {
            char *line = nullptr;
            GIOStatus result;
            while ((result = g_io_channel_read_line(c, &line, nullptr, nullptr, nullptr)) ==
                   G_IO_STATUS_NORMAL) {
                geometry(line);
                g_free(line);
            }
            if (result == G_IO_STATUS_AGAIN) return G_SOURCE_CONTINUE;
            app.tracking = false;
            if (s.pen) send_event(ESCAPE);
            return G_SOURCE_REMOVE;
        },
        nullptr);
    g_io_channel_unref(ch);
}

const ext_image_copy_capture_frame_v1_listener frame_listener = {
    [](void *, Frame *, uint32_t transform) { cap.transform = transform; },
    [](void *, Frame *, int32_t, int32_t, int32_t, int32_t) {},
    [](void *, Frame *, uint32_t, uint32_t, uint32_t) {},
    [](void *, Frame *frame) {
        ext_image_copy_capture_frame_v1_destroy(frame);
        cap.frame = nullptr;
        cap.ready = true;
    },
    [](void *, Frame *, uint32_t) {
        if (s.phase == LIVE) {
            app.stop_reason = "Source lost";
            send_event(FINISH);
        } else
            fail("Couldn’t read this source");
    },
};

void request_frame() {
    cap.frame = ext_image_copy_capture_session_v1_create_frame(cap.session);
    ext_image_copy_capture_frame_v1_add_listener(cap.frame, &frame_listener, nullptr);
    ext_image_copy_capture_frame_v1_attach_buffer(cap.frame, cap.buffer);
    if (!cap.started) ext_image_copy_capture_frame_v1_damage_buffer(cap.frame, 0, 0, cap.w, cap.h);
    ext_image_copy_capture_frame_v1_capture(cap.frame);
}

gboolean deliver(gpointer) {
    auto [x, y, w, h] = cap.crop;
    if (cap.ready) {
        if (cap.transform != WL_OUTPUT_TRANSFORM_NORMAL) {
            fail("Rotated output · choose a window");
            return G_SOURCE_REMOVE;
        }
        cap.latest.resize(size_t(w) * h * 4);
        for (int row = 0; row < h; ++row)
            memcpy(cap.latest.data() + row * w * 4, cap.data + ((row + y) * cap.w + x) * 4, w * 4);
        cap.ready = false;
        if (!cap.started) {
            cap.started = true;
            start_media(w, h);
            if (!cap.session) return G_SOURCE_REMOVE;
        }
        request_frame();
    }
    if (cap.started) push_video(cap.latest.data(), w * 4);
    return G_SOURCE_CONTINUE;
}

void allocate() {
    if (cap.format == UINT32_MAX || cap.w <= 0 || cap.h <= 0 || int64_t(cap.w) * cap.h > INT32_MAX / 4) {
        fail("No compatible capture buffer");
        return;
    }
    glint_crop(&s, &cap.crop, output().box.width, output().box.height, cap.w, cap.h);
    auto [x, y, w, h] = cap.crop;
    if (w < 2 || h < 2 || x < 0 || y < 0 || x + w > cap.w || y + h > cap.h) {
        fail("Choose a larger area");
        return;
    }
    int size = cap.w * cap.h * 4;
    int fd = memfd_create("glint", MFD_CLOEXEC);
    if (fd >= 0 && ftruncate(fd, size) == 0) {
        auto data = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (data != MAP_FAILED) cap.data = static_cast<unsigned char *>(data);
    }
    if (!cap.data) {
        if (fd >= 0) close(fd);
        fail("Can’t allocate video buffer");
        return;
    }
    auto pool = wl_shm_create_pool(shm, fd, size);
    cap.buffer = wl_shm_pool_create_buffer(pool, 0, cap.w, cap.h, cap.w * 4, cap.format);
    wl_shm_pool_destroy(pool);
    close(fd);
    request_frame();
    cap.timer = g_timeout_add(33, deliver, nullptr);
}

const ext_image_copy_capture_session_v1_listener session_listener = {
    [](void *, Session *, uint32_t w, uint32_t h) {
        if (cap.buffer && (int(w) != cap.w || int(h) != cap.h)) {
            if (s.phase == LIVE) {
                app.stop_reason = "Source resized";
                send_event(FINISH);
            } else
                fail("Source resized · try again");
            return;
        }
        cap.w = w;
        cap.h = h;
    },
    [](void *, Session *, uint32_t f) {
        if (f == WL_SHM_FORMAT_XRGB8888 || f == WL_SHM_FORMAT_ARGB8888) cap.format = f;
    },
    [](void *, Session *, wl_array *) {},
    [](void *, Session *, uint32_t, wl_array *) {},
    [](void *, Session *) {
        if (!cap.buffer) allocate();
    },
    [](void *, Session *) {
        if (s.phase == LIVE) {
            app.stop_reason = "Source stopped";
            send_event(FINISH);
        } else
            fail("Unavailable or protected source");
    },
};
}

void discover() {
    auto display = gdk_wayland_display_get_wl_display(gdk_display_get_default());
    auto r = wl_display_get_registry(display);
    wl_registry_add_listener(r, &registry_listener, nullptr);
    wl_display_roundtrip(display);
    wl_display_roundtrip(display);
    wl_display_roundtrip(display);
    track();
}

void capture() {
    if (s.mode == AUDIO) return start_media(0, 0);
    if (!copies || !shm) return fail("Image capture isn’t supported");
    ext_image_capture_source_v1 *source;
    if (s.mode == WINDOW) {
        auto w = target();
        if (!windows || !w || !w->handle) return fail("Choose an available window");
        source = ext_foreign_toplevel_image_capture_source_manager_v1_create_source(windows, w->handle);
        s.ink = app.tracking && w->box.width > 0;
    } else {
        if (!screens) return fail("Output capture isn’t supported");
        auto monitor = gdk_wayland_monitor_get_wl_output(output().monitor);
        source = ext_output_image_capture_source_manager_v1_create_source(screens, monitor);
        s.ink = 1;
    }
    bool paint_cursor = s.mode == WINDOW || s.show_cursor;
    cap.session = ext_image_copy_capture_manager_v1_create_session(
        copies, source, paint_cursor ? EXT_IMAGE_COPY_CAPTURE_MANAGER_V1_OPTIONS_PAINT_CURSORS : 0);
    ext_image_capture_source_v1_destroy(source);
    ext_image_copy_capture_session_v1_add_listener(cap.session, &session_listener, nullptr);
}

void release_capture() {
    if (cap.timer) g_source_remove(cap.timer);
    if (cap.frame) ext_image_copy_capture_frame_v1_destroy(cap.frame);
    if (cap.session) ext_image_copy_capture_session_v1_destroy(cap.session);
    if (cap.buffer) wl_buffer_destroy(cap.buffer);
    if (cap.data) munmap(cap.data, size_t(cap.w) * cap.h * 4);
    cap = {};
}

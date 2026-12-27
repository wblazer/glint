#include "app.hpp"
#include <gtk-layer-shell.h>
#include <glib-unix.h>

namespace {
gboolean begin(gpointer) {
    if (s.phase == STARTING) capture();
    return G_SOURCE_REMOVE;
}

gboolean lifecycle(gpointer) {
    double age = now() - app.phase_time;
    if (s.phase == STARTING && age > 10) fail("Source didn’t respond");
    if (s.phase == SAVING && age > 30) fail("Encoder didn’t finish");
    if (s.phase == SAVED && app.hover)
        app.phase_time = now();
    else if (s.phase == SAVED && age > 7)
        send_event(CLOSE);
    return G_SOURCE_CONTINUE;
}

void reveal() {
    auto uri = g_filename_to_uri(app.file.c_str(), nullptr, nullptr);
    if (!uri) return;
    const char *files[] = {uri, nullptr};
    auto bus = g_application_get_dbus_connection(G_APPLICATION(app.gtk));
    if (bus)
        g_dbus_connection_call(
            bus, "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
            "org.freedesktop.FileManager1", "ShowItems", g_variant_new("(^ass)", files, ""), nullptr,
            G_DBUS_CALL_FLAGS_NONE, 2500, nullptr,
            [](GObject *object, GAsyncResult *res, gpointer) {
                auto reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(object), res, nullptr);
                if (reply)
                    g_variant_unref(reply);
                else {
                    auto open = g_subprocess_new(G_SUBPROCESS_FLAGS_NONE, nullptr, "xdg-open",
                                                 app.directory.c_str(), nullptr);
                    if (open) g_object_unref(open);
                }
            },
            nullptr);
    g_free(uri);
}

void open_app(int command, const char *directory) {
    glint_reset(&s);
    app.phase_time = now();
    app.directory = directory;
    discover();
    setup_ui();
    devices();
    g_timeout_add(150, lifecycle, nullptr);
    auto interrupt = [](gpointer) -> gboolean {
        send_event(CLOSE);
        return G_SOURCE_CONTINUE;
    };
    g_unix_signal_add(SIGINT, interrupt, nullptr);
    g_unix_signal_add(SIGTERM, interrupt, nullptr);
    send_event(command == TOGGLE ? AREA : command);
}

int command_line(GtkApplication *, GApplicationCommandLine *line, gpointer) {
    int argc;
    auto args = g_application_command_line_get_arguments(line, &argc);
    char *end = nullptr;
    auto op = argc == 3 ? strtol(args[1], &end, 10) : 0;
    if (!end || *end || !g_path_is_absolute(args[2]) ||
        (op != TOGGLE && op != AREA && op != AUDIO && op != FINISH && op != PEN && op != CLOSE)) {
        g_strfreev(args);
        return 2;
    }
    if (!app.panel) {
        if (op == PEN || op == FINISH || op == CLOSE) {
            g_application_command_line_printerr(line, "Glint isn’t running\n");
            g_strfreev(args);
            return 1;
        }
        if (!gtk_layer_is_supported()) {
            g_application_command_line_printerr(line, "Glint needs a Wayland compositor with layer shell\n");
            g_strfreev(args);
            return 1;
        }
        open_app(op, args[2]);
    } else {
        if ((s.phase == SAVED || s.phase == FAILED) && op != CLOSE) app.directory = args[2];
        if (op == AUDIO && s.phase == LIVE && s.mode == AUDIO) op = FINISH;
        send_event(op);
    }
    g_strfreev(args);
    return 0;
}
}

void send_event(int op, int value) {
    int before = s.phase;
    int old_menu = s.menu;
    auto action = glint_event(&s, op, value);
    if (s.phase != before) {
        app.dragging = false;
        app.phase_time = now();
        app.focus = app.hover = app.pressed = 0;
        if (s.phase == LIVE) app.started = app.silent_since = app.phase_time;
    }
    if (s.menu != old_menu) {
        app.scroll = 0;
        app.row = -1;
    }
    if (!s.pen) app.drawing = false;
    switch (action) {
    case SHUT:
        g_application_quit(G_APPLICATION(app.gtk));
        return;
    case BEGIN:
        app.stop_reason.clear();
        g_timeout_add(250, begin, nullptr);
        break;
    case END:
        release_capture();
        finish_media();
        break;
    case REVEAL:
        reveal();
        break;
    case RESET:
        app.levels.fill(0);
        app.message.clear();
        app.copied = false;
        [[fallthrough]];
    case ERASE:
        app.strokes.clear();
        break;
    case REVERT:
        if (!app.strokes.empty()) app.strokes.pop_back();
        break;
    }
    refresh_panel();
    update_canvases();
}

void fail(const string &msg) {
    release_capture();
    release_media();
    app.message = msg;
    send_event(FAULT);
}

int main(int argc, char **argv) {
    const char *usage = "Glint — Wayland recorder\n"
                        "  glint [--output-dir PATH] [toggle|start|audio|stop|draw|cancel]\n"
                        "  toggle   Open area selection, dismiss setup, or finish recording\n"
                        "  start    Open setup without toggling an active session\n"
                        "  audio    Prepare an audio note, or finish the current note\n"
                        "  draw     Switch between ink and pointer while recording\n"
                        "  stop     Finish recording or dismiss setup\n"
                        "  cancel   Dismiss setup; live recordings are saved\n"
                        "  PATH defaults to GLINT_OUTPUT_DIR or ~/Videos/Recordings\n";
    int op = TOGGLE;
    const char *directory = g_getenv("GLINT_OUTPUT_DIR");
    for (int i = 1; i < argc; ++i) {
        string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            g_print("%s", usage);
            return 0;
        }
        if (arg == "--output-dir" && i + 1 < argc)
            directory = argv[++i];
        else if (arg == "start")
            op = AREA;
        else if (arg == "audio")
            op = AUDIO;
        else if (arg == "stop")
            op = FINISH;
        else if (arg == "draw")
            op = PEN;
        else if (arg == "toggle")
            op = TOGGLE;
        else if (arg == "cancel")
            op = CLOSE;
        else {
            g_printerr("%s", usage);
            return 2;
        }
    }
    auto dir = directory && *directory ? g_canonicalize_filename(directory, nullptr)
                                       : g_build_filename(g_get_home_dir(), "Videos", "Recordings", nullptr);
    auto number = g_strdup_printf("%d", op);
    char *params[] = {argv[0], number, dir, nullptr};
    gdk_set_allowed_backends("wayland");
    g_set_prgname(app_id);
    g_set_application_name("Glint");
    app.gtk = gtk_application_new(app_id, G_APPLICATION_HANDLES_COMMAND_LINE);
    g_signal_connect(app.gtk, "command-line", G_CALLBACK(command_line), nullptr);
    int status = g_application_run(G_APPLICATION(app.gtk), 3, params);
    g_free(number);
    g_free(dir);
    g_object_unref(app.gtk);
    return status;
}

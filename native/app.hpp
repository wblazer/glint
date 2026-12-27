#pragma once
#include <gtk/gtk.h>
#include <gdk/gdkwayland.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <string>
#include <vector>
#include "core.h"
#include "ids.h"
#include "ext-foreign-toplevel-list.h"

using std::string;
using std::vector;
using Box = cairo_rectangle_int_t;
using Handle = ext_foreign_toplevel_handle_v1;
constexpr char app_id[] = "io.github.glint.Recorder";
constexpr int panel_width = 612, panel_height = 366, bar_y = 12, bar_h = 48;
constexpr int colors[] = {0xff5d62, 0xffc24a, 0x46dfaa, 0x53baff, 0xb08aff, 0xffffff};
struct Window {
    Handle *handle;
    string title, app, id;
    Box box{};
    bool visible = false;
};
struct Device {
    string name, label;
};
struct Point {
    double x, y;
};
struct Stroke {
    int color, width;
    vector<Point> points;
};
struct Canvas {
    GtkWidget *widget;
    GdkMonitor *monitor;
    Box box;
};
struct App {
    glint_Session s{};
    GtkApplication *gtk{};
    GtkWidget *panel{};
    vector<Canvas> canvases;
    int output = 0;
    bool picked_output = false;
    std::deque<Window> windows;
    vector<Device> mics, monitors;
    vector<Stroke> strokes;
    Box panel_box{};
    string directory, message, file;
    string stop_reason;
    bool dragging = false, drawing = false, tracking = false, copied = false;
    double started = 0, phase_time = 0, silent_since = 0;
    std::array<double, 13> levels{};
    int hover = 0, pressed = 0, scroll = 0, focus = 0, row = -1;
    double hover_time = 0;
};
inline App app;
inline auto &s = app.s;
inline double now() { return g_get_monotonic_time() / 1e6; }
inline Canvas &output() { return app.canvases.at(app.output); }
inline Window *target() {
    if (s.mode != WINDOW || s.target < 0 || s.target >= int(app.windows.size())) return nullptr;
    return &app.windows[s.target];
}
inline Box drawing_box() {
    if (s.mode == AREA) return {output().box.x + s.x, output().box.y + s.y, s.w, s.h};
    if (auto w = target()) return w->box;
    return output().box;
}
inline bool contains(Box b, double x, double y) {
    return x >= b.x && y >= b.y && x < b.x + b.width && y < b.y + b.height;
}
void send_event(int op, int value = 0);
void fail(const string &msg);
void update_canvases();
void setup_ui();
void refresh_panel();
void animate();
void draw_ink(cairo_t *cr, int w, int h);
void discover();
void capture();
void release_capture();
void start_media(int w, int h);
void push_video(const unsigned char *pixels, int stride);
void finish_media();
void release_media();
void handoff();
void devices();

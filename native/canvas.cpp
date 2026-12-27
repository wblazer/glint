#include "paint.hpp"
#include <gtk-layer-shell.h>
#include <gdk/gdkkeysyms.h>

using namespace paint;

void draw_ink(cairo_t *c, int w, int h) {
    cairo_save(c);
    cairo_rectangle(c, 0, 0, w, h);
    cairo_clip(c);
    if (s.board) {
        color(c, 0x191a22);
        cairo_paint(c);
        int spacing = std::max(12, int(24. * w / std::max(1, drawing_box().width)));
        for (int y = spacing / 2; y < h; y += spacing)
            for (int x = spacing / 2; x < w; x += spacing)
                dot(c, x, y, spacing / 22., 0xaeb9cb, .25);
    }
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
    for (const auto &line : app.strokes) {
        const auto &p = line.points;
        if (p.empty()) continue;
        cairo_move_to(c, p.front().x * w, p.front().y * h);
        for (size_t i = 1; i + 1 < p.size(); ++i) {
            double x = p[i].x * w, y = p[i].y * h;
            cairo_curve_to(c, x, y, x, y, (x + p[i + 1].x * w) / 2, (y + p[i + 1].y * h) / 2);
        }
        cairo_line_to(c, p.back().x * w, p.back().y * h);
        double width = line.width * double(w) / std::max(1, drawing_box().width);
        cairo_set_line_width(c, width + 2);
        color(c, 0x13131b, .24);
        cairo_stroke_preserve(c);
        cairo_set_line_width(c, width);
        color(c, colors[line.color]);
        cairo_stroke(c);
    }
    cairo_restore(c);
}

namespace {
gboolean paint_canvas(GtkWidget *, cairo_t *c, Canvas *canvas) {
    clear(c);
    auto [x, y, w, h] = canvas->box;
    if (s.phase == LIVE) {
        auto b = drawing_box();
        if (s.mode != WINDOW || target()->visible) {
            cairo_translate(c, b.x - x, b.y - y);
            draw_ink(c, b.width, b.height);
            if (s.board) {
                auto r = pill_box();
                cairo_set_operator(c, CAIRO_OPERATOR_CLEAR);
                round(c, app.panel_box.x + r.x - b.x, app.panel_box.y + r.y - b.y, r.width, r.height,
                      bar_h / 2);
                cairo_fill(c);
            }
        }
    } else if (s.phase == SETUP && (s.mode == AREA || s.mode == SCREEN)) {
        bool active = canvas == &output();
        if (s.mode == AREA || !active) fill(c, 0, 0, w, h, 0, 0x070819, active && !s.w ? .22 : .48);
        if (active && s.mode == AREA && s.w && s.h) {
            cairo_set_operator(c, CAIRO_OPERATOR_CLEAR);
            cairo_rectangle(c, s.x, s.y, s.w, s.h);
            cairo_fill(c);
            cairo_set_operator(c, CAIRO_OPERATOR_OVER);
            round(c, s.x - .75, s.y - .75, s.w + 1.5, s.h + 1.5, 2);
            color(c, 0xffffff);
            cairo_set_line_width(c, 1.5);
            cairo_stroke(c);
            for (int i : {s.x, s.x + s.w})
                for (int j : {s.y, s.y + s.h}) {
                    dot(c, i, j, 5, 0x16161c, .45);
                    dot(c, i, j, 3.75, paper);
                }
            int cx = std::clamp(s.x + s.w / 2, 75, w - 75);
            int cy = s.y + s.h < h - 48 ? s.y + s.h + 25 : std::max(19, s.y - 25);
            shell(c, cx - 62, cy - 14, 124, 28, 14);
            text(c, std::to_string(s.w) + " × " + std::to_string(s.h), cx, cy, 12, paper, 0, false, true);
        } else if (active && s.mode == SCREEN) {
            round(c, 1, 1, w - 2, h - 2, 4);
            color(c, coral);
            cairo_set_line_width(c, 2);
            cairo_stroke(c);
        } else if (active && !s.menu) {
            int cx = w / 2, cy = h / 2;
            shell(c, cx - 101, cy - 20, 202, 40, 20);
            text(c, "Drag to select an area", cx, cy, 14, paper);
        }
        if (app.panel_box.width) {
            auto b = pill_box();
            cairo_set_operator(c, CAIRO_OPERATOR_CLEAR);
            round(c, app.panel_box.x - x + b.x, app.panel_box.y - y + b.y, b.width, b.height, b.height / 2.);
            cairo_fill(c);
            if (s.menu) {
                auto menu = menu_box();
                round(c, app.panel_box.x - x + menu.x, app.panel_box.y - y + menu.y, menu.width, menu.height,
                      20);
                cairo_fill(c);
            }
        }
    }
    return TRUE;
}

void point(Canvas *canvas, double x, double y) {
    if (!app.drawing || app.strokes.empty()) return;
    auto b = drawing_box();
    app.strokes.back().points.push_back(
        {(x + canvas->box.x - b.x) / b.width, (y + canvas->box.y - b.y) / b.height});
    gtk_widget_queue_draw(canvas->widget);
}
glint_Drag drag;
gboolean press(GtkWidget *, GdkEventButton *e, Canvas *canvas) {
    if (e->button == 3) {
        if (s.pen)
            send_event(PEN);
        else
            send_event(ESCAPE);
        return TRUE;
    }
    if (e->button != 1) return FALSE;
    if (s.phase == SETUP) {
        if (s.menu) {
            send_event(ESCAPE);
            return TRUE;
        }
        int next = int(canvas - app.canvases.data());
        if (next != app.output) {
            s.w = 0;
            s.h = 0;
        }
        app.output = next;
        app.picked_output = true;
        if (s.mode == AREA) {
            app.dragging = true;
            glint_begin_drag(&s, &drag, int(e->x), int(e->y));
            glint_drag(&s, &drag, int(e->x), int(e->y), canvas->box.width, canvas->box.height);
        }
        update_canvases();
    } else if (s.pen && s.phase == LIVE) {
        app.drawing = true;
        app.strokes.push_back({s.color, s.width, {}});
        point(canvas, e->x, e->y);
    }
    return TRUE;
}

gboolean motion(GtkWidget *, GdkEventMotion *e, Canvas *canvas) {
    if (app.dragging) {
        glint_drag(&s, &drag, int(e->x), int(e->y), canvas->box.width, canvas->box.height);
        gtk_widget_queue_draw(canvas->widget);
    } else if (s.phase == SETUP && s.mode == AREA) {
        const char *names[] = {"crosshair", "move", "ns-resize", "ew-resize", "nwse-resize", "nesw-resize"};
        int index = canvas == &output() ? glint_handle(&s, int(e->x), int(e->y)) : 0;
        auto cursor = gdk_cursor_new_from_name(gtk_widget_get_display(canvas->widget), names[index]);
        gdk_window_set_cursor(gtk_widget_get_window(canvas->widget), cursor);
        if (cursor) g_object_unref(cursor);
    } else
        point(canvas, e->x, e->y);
    return TRUE;
}

gboolean release(GtkWidget *, GdkEventButton *e, Canvas *canvas) {
    if (app.dragging && e->button == 1) {
        glint_drag(&s, &drag, int(e->x), int(e->y), canvas->box.width, canvas->box.height);
        if (!glint_valid(&s)) glint_select(&s, 0, 0, 0, 0);
        app.dragging = false;
        refresh_panel();
        update_canvases();
    }
    app.drawing = false;
    return TRUE;
}
gboolean key(GtkWidget *, GdkEventKey *e, gpointer) {
    if (e->keyval == GDK_KEY_Escape)
        send_event(ESCAPE);
    else if (e->keyval == GDK_KEY_Tab || e->keyval == GDK_KEY_ISO_Left_Tab)
        cycle_focus(e->state & GDK_SHIFT_MASK);
    else if (e->keyval == GDK_KEY_Down || e->keyval == GDK_KEY_Up)
        cycle_focus(e->keyval == GDK_KEY_Up);
    else if (e->keyval == GDK_KEY_Return || e->keyval == GDK_KEY_space)
        choose_focus();
    else if (s.pen && e->keyval == GDK_KEY_z && e->state & GDK_CONTROL_MASK)
        send_event(UNDO);
    else if (s.phase == SETUP && e->keyval >= GDK_KEY_1 && e->keyval <= GDK_KEY_4)
        send_event(e->keyval - GDK_KEY_1 + AREA);
    else
        return FALSE;
    return TRUE;
}
}

void update_canvases() {
    if (!app.panel) return;
    bool setup = s.phase == SETUP && (s.mode == AREA || s.mode == SCREEN);
    bool ink = s.phase == LIVE && s.mode != AUDIO && s.ink && (s.pen || !app.strokes.empty());
    for (auto &canvas : app.canvases) {
        auto widget = canvas.widget;
        if (!setup && !ink) {
            gtk_widget_hide(widget);
            continue;
        }
        auto b = canvas.box;
        auto region = cairo_region_create();
        if (setup) {
            Box all{0, 0, b.width, b.height};
            cairo_region_union_rectangle(region, &all);
        } else if (s.pen && (!target() || target()->visible)) {
            auto draw = drawing_box();
            draw.x -= b.x;
            draw.y -= b.y;
            cairo_region_union_rectangle(region, &draw);
        }
        if (app.panel_box.width) {
            auto r = pill_box();
            r.x += app.panel_box.x - b.x;
            r.y += app.panel_box.y - b.y;
            cairo_region_subtract_rectangle(region, &r);
            if (s.menu) {
                auto menu = menu_box();
                menu.x += app.panel_box.x - b.x;
                menu.y += app.panel_box.y - b.y;
                cairo_region_subtract_rectangle(region, &menu);
            }
        }
        gtk_layer_set_keyboard_mode(GTK_WINDOW(widget), setup || s.pen
                                                            ? GTK_LAYER_SHELL_KEYBOARD_MODE_EXCLUSIVE
                                                            : GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
        gtk_widget_input_shape_combine_region(widget, region);
        cairo_region_destroy(region);
        gtk_widget_show(widget);
        auto cursor = gdk_cursor_new_from_name(gtk_widget_get_display(widget),
                                               s.mode == SCREEN && setup ? "pointer" : "crosshair");
        gdk_window_set_cursor(gtk_widget_get_window(widget), cursor);
        if (cursor) g_object_unref(cursor);
        gtk_widget_queue_draw(widget);
    }
}

void setup_ui() {
    auto display = gdk_display_get_default();
    app.canvases.resize(gdk_display_get_n_monitors(display));
    int index = 0;
    for (auto &canvas : app.canvases) {
        auto widget = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        auto win = GTK_WINDOW(widget);
        canvas.widget = widget;
        canvas.monitor = gdk_display_get_monitor(display, index++);
        gdk_monitor_get_geometry(canvas.monitor, &canvas.box);
        gtk_layer_init_for_window(win);
        gtk_layer_set_namespace(win, "glint-ink");
        gtk_layer_set_layer(win, GTK_LAYER_SHELL_LAYER_OVERLAY);
        gtk_layer_set_monitor(win, canvas.monitor);
        gtk_layer_set_exclusive_zone(win, -1);
        for (int i = 0; i < 4; i++)
            gtk_layer_set_anchor(win, GtkLayerShellEdge(i), true);
        gtk_widget_set_app_paintable(widget, true);
        gtk_widget_set_visual(widget, gdk_screen_get_rgba_visual(gtk_widget_get_screen(widget)));
        gtk_widget_add_events(widget,
                              GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
        g_signal_connect(widget, "draw", G_CALLBACK(paint_canvas), &canvas);
        g_signal_connect(widget, "button-press-event", G_CALLBACK(press), &canvas);
        g_signal_connect(widget, "button-release-event", G_CALLBACK(release), &canvas);
        g_signal_connect(widget, "motion-notify-event", G_CALLBACK(motion), &canvas);
        g_signal_connect(widget, "key-press-event", G_CALLBACK(key), nullptr);
    }
    auto changed = +[](GdkDisplay *, GdkMonitor *, gpointer) {
        if (s.phase == LIVE || s.phase == STARTING) {
            app.stop_reason = "Display changed";
            send_event(FINISH);
        } else if (s.phase != SAVING)
            send_event(CLOSE);
    };
    g_signal_connect(display, "monitor-removed", G_CALLBACK(changed), nullptr);
    g_signal_connect(display, "monitor-added", G_CALLBACK(changed), nullptr);
    setup_panel();
    g_signal_connect(app.panel, "key-press-event", G_CALLBACK(key), nullptr);
}

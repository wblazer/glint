#include "paint.hpp"
#include <gtk-layer-shell.h>

using namespace paint;
namespace {
struct Spring {
    double x = 0, v = 0, goal = 0;
    bool step(double dt) {
        if (x == goal) return false;
        x = glint_spring(x, &v, goal, dt);
        return true;
    }
};
struct Cell {
    glint_Chip item{};
    Spring left, width, active, over, down;
};
Cell cells[40];
vector<int> order;
Spring width{80}, reveal, menu;
double last;
guint ticker;
constexpr int middle = bar_y + bar_h / 2;
constexpr int menu_w = 316, menu_y = bar_y + bar_h + 6, row_h = 36, page = 6;
struct Choice {
    string label;
    int index;
    bool checked;
};

vector<Choice> choices() {
    vector<Choice> rows;
    if (s.menu == WINDOW) {
        int i = 0;
        for (auto &win : app.windows) {
            if (win.handle && win.app != app_id)
                rows.push_back({win.title.empty() ? win.app : win.title, i, s.target == i});
            ++i;
        }
    } else if (s.menu) {
        int pick = s.menu == MIC ? s.mic : s.sound;
        rows.push_back({"Off", -1, pick < 0});
        for (auto &item : s.menu == MIC ? app.mics : app.monitors) {
            int index = int(rows.size()) - 1;
            rows.push_back({item.label, index, pick == index});
        }
    }
    return rows;
}
string label(int op) {
    switch (op) {
    case AREA:
        return "Area";
    case SCREEN:
        return "Screen";
    case WINDOW:
        return "Window";
    case AUDIO:
        return "Audio";
    case MIC:
        return "Microphone";
    case SOUND:
        return "System audio";
    case CURSOR:
        return s.show_cursor ? "Hide cursor in recording" : "Show cursor in recording";
    case RECORD:
        return "Record";
    case FINISH:
        return "Stop recording";
    case CLOSE:
        return "Dismiss";
    case GRIP:
        return "Drag to move";
    case UNDO:
        return "Undo stroke";
    case CLEAR:
        return "Clear ink";
    case BOARD:
        return s.board ? "Show desktop" : "Whiteboard";
    case WEIGHT:
        return "Pen · " + std::to_string(s.width) + " px";
    case FOLDER:
        return "Show file";
    case RETRY:
        return "Try again";
    case PEN:
        return s.pen ? "Use pointer" : "Draw";
    }
    if (op >= SWATCH && op < SWATCH + 6) {
        const char *names[] = {"Coral", "Amber", "Mint", "Sky", "Lilac", "White"};
        return names[op - SWATCH];
    }
    return "";
}
string hint(int id) {
    if (id == MIC) return label(id) + " · " + (s.mic < 0 ? "Off" : app.mics[s.mic].label);
    if (id == SOUND) return label(id) + " · " + (s.sound < 0 ? "Off" : app.monitors[s.sound].label);
    if (id == WINDOW && target()) return target()->title;
    if (id == RECORD && !glint_valid(&s)) {
        if (s.mode == AREA) return "Select an area first";
        return s.mode == WINDOW ? "Choose a window" : "Choose an audio source";
    }
    return label(id);
}
void line(cairo_t *c, std::initializer_list<Point> points) {
    cairo_new_sub_path(c);
    for (auto p : points)
        cairo_line_to(c, p.x, p.y);
}
void icon(cairo_t *c, int id, double x, double y, int rgb, bool on = true) {
    cairo_save(c);
    cairo_translate(c, x, y);
    color(c, rgb);
    cairo_set_line_width(c, 1.65);
    switch (id) {
    case AREA:
        for (int i = 0; i < 4; i++) {
            line(c, {{-7, -3}, {-7, -7}, {-3, -7}});
            cairo_rotate(c, pi / 2);
        }
        round(c, -3, -3, 6, 6, 1);
        break;
    case SCREEN:
        round(c, -8, -7, 16, 11.5, 2);
        line(c, {{0, 5}, {0, 7}});
        line(c, {{-4, 7.5}, {4, 7.5}});
        break;
    case WINDOW:
        round(c, -8, -7, 16, 14, 2.5);
        line(c, {{-8, -2}, {8, -2}});
        line(c, {{-5, -4.5}, {-4.8, -4.5}});
        break;
    case AUDIO:
        for (int i = -2; i <= 2; i++) {
            double h = i == 0 ? 8 : std::abs(i) == 1 ? 5 : 2;
            line(c, {{i * 3.6, -h}, {i * 3.6, h}});
        }
        break;
    case MIC:
        round(c, -3, -8, 6, 10.5, 3);
        cairo_new_sub_path(c);
        cairo_arc(c, 0, -.5, 6.25, 0, pi);
        line(c, {{0, 6}, {0, 8}});
        break;
    case SOUND:
        line(c, {{-8, -3}, {-5, -3}, {0, -7}, {0, 7}, {-5, 3}, {-8, 3}, {-8, -3}});
        for (int r : {5, 8}) {
            cairo_new_sub_path(c);
            cairo_arc(c, 0, 0, r, -.72, .72);
        }
        break;
    case CURSOR:
        line(c, {{-7, -8}, {-4, 7}, {-.5, 3}, {4, 8}, {7, 5}, {2.5, 0}, {7, -2}});
        cairo_close_path(c);
        break;
    case PEN:
        line(c, {{-7, 7}, {-6, 2.5}, {4, -7.5}, {7.5, -4}, {-2.5, 6}, {-7, 7}});
        line(c, {{1.4, -4.9}, {4.9, -1.4}});
        break;
    case UNDO:
        line(c, {{-3, -7}, {-7, -3}, {-3, 1}});
        line(c, {{-6, -3}, {2, -3}});
        cairo_arc(c, 2, 1.5, 4.5, -pi / 2, pi / 2);
        cairo_line_to(c, -3, 6);
        break;
    case CLEAR:
        line(c, {{-5, -4}, {-4, 7}, {4, 7}, {5, -4}});
        line(c, {{-7, -4}, {7, -4}});
        line(c, {{-2, -7}, {2, -7}});
        break;
    case BOARD:
        round(c, -7.5, -6.5, 15, 11, 2);
        line(c, {{-3, 4.5}, {-5, 7.5}});
        line(c, {{3, 4.5}, {5, 7.5}});
        line(c, {{-4, -1}, {-1, 1}, {3, -3}});
        break;
    case CLOSE:
        line(c, {{-4.5, -4.5}, {4.5, 4.5}});
        line(c, {{4.5, -4.5}, {-4.5, 4.5}});
        break;
    case COMPLETE:
        line(c, {{-5, 0}, {-1, 4}, {6, -4}});
        break;
    }
    cairo_stroke(c);
    if (!on) {
        for (int i : {0, 1}) {
            color(c, i ? rgb : 0x18181e);
            cairo_set_line_width(c, i ? 1.6 : 4.3);
            if (id == CURSOR)
                line(c, {{-8, 8}, {8, -8}});
            else
                line(c, {{-7, -7}, {7, 7}});
            cairo_stroke(c);
        }
    }
    cairo_restore(c);
}
void render_cell(cairo_t *c, int id, double x, double w) {
    auto &cell = cells[id];
    auto over = cell.over.x, active = cell.active.x;
    double cx = x + w / 2, y = middle;
    int ink = over > .4 || active > .4 ? paper : muted;
    cairo_save(c);
    cairo_translate(c, cx, y);
    double scale = 1 - cell.down.x * .085;
    cairo_scale(c, scale, scale);
    cairo_translate(c, -cx, -y);
    if (id == GRIP) {
        for (int i : {-1, 1})
            for (int j : {-1, 0, 1})
                dot(c, cx + 2.15 * i, y + 4.2 * j, 1.15, ink, .68 + over * .32);
    } else if (id == DIVIDER) {
        fill(c, cx - .5, y - 9, 1, 18, .5, paper, .14);
    } else if (id == RECORD) {
        fill(c, x, y - 18, w, 36, 18, paper, .105 + .895 * active);
        dot(c, x + 21, y, 6, coral, .55 + active * .45);
        text(c, "Record", x + 36, y, 13, active > .5 ? 0x141419 : muted, 0, true);
    } else if (id == CLOCK) {
        double pulse = .5 + .5 * std::sin((now() - app.started) * 4.5);
        dot(c, x + 12, y, 7.5 + pulse * 2, coral, .16 - .12 * pulse);
        dot(c, x + 12, y, 5, coral);
        int t = int(now() - app.started);
        char buf[32];
        g_snprintf(buf, sizeof(buf), "%02d:%02d", t / 60, t % 60);
        text(c, buf, x + 27, y, 15, paper, 0, true, true);
    } else if (id == LEVEL) {
        if (now() - app.silent_since > 4)
            text(c, "Quiet", cx, y, 12, 0xffc24a);
        else
            for (int i = 0; i < 13; i++) {
                double h = 3 + app.levels[i] * 21;
                fill(c, x + 3 + i * 3.7, y - h / 2, 2.2, h, 1.1, paper, .47 + .5 * i / 13.);
            }
    } else if (id == FINISH) {
        dot(c, cx, y, 18, coral);
        dot(c, cx, y, 18, paper, over * .14);
        fill(c, cx - 6, y - 6, 12, 12, 3, 0xffffff);
    } else if (id == MESSAGE) {
        if (s.phase == FAILED) {
            dot(c, x + 15, y, 9, coral, .19);
            text(c, "!", x + 15, y, 13, coral);
            text(c, app.message, x + 33, y, 13, paper, w - 36, true);
        } else if (s.phase == SAVED) {
            dot(c, x + 15, y, 11, mint, .14);
            icon(c, COMPLETE, x + 15, y, mint);
            string result = app.copied ? "Saved · File copied" : "Saved · Copy failed";
            if (!app.stop_reason.empty()) result = app.stop_reason + " · Saved";
            text(c, result, x + 34, y, 13, paper, w - 36, true);
        } else {
            color(c, paper);
            cairo_set_line_width(c, 2);
            double t = now() * 6;
            cairo_arc(c, x + 15, y, 7, t, t + 4.5);
            cairo_stroke(c);
            text(c, s.phase == STARTING ? "Starting" : "Saving", x + 34, y, 14, paper, 0, true);
        }
    } else if (id >= SWATCH) {
        dot(c, cx, y, 7.7 + over, colors[id - SWATCH]);
        color(c, colors[id - SWATCH], active);
        cairo_set_line_width(c, 1.5);
        cairo_arc(c, cx, y, 10.6, 0, 2 * pi);
        cairo_stroke(c);
    } else {
        bool input = id == MIC || id == SOUND;
        fill(c, x, y - 18, w, 36, 18, paper, .095 * over + (input ? 0 : .12 * active));
        if (id == CURSOR) {
            icon(c, id, cx, y, cell.item.selected ? mint : ink, cell.item.selected);
        } else if (input) {
            icon(c, id, cx - 6, y, cell.item.selected ? mint : ink, cell.item.selected);
            color(c, ink);
            cairo_set_line_width(c, 1.5);
            line(c, {{cx + 9, y - 1}, {cx + 12, y + 2}, {cx + 15, y - 1}});
            cairo_stroke(c);
        } else if (id >= AREA && id <= AUDIO) {
            double inset = id == AREA ? 11 : id == AUDIO ? 8 : id == SCREEN ? 5 : 3;
            icon(c, id, x + 18 + inset * active, y, ink);
            if (w > 55 && cell.item.selected) {
                cairo_save(c);
                cairo_rectangle(c, x + 34, y - 16, w - 38, 32);
                cairo_clip(c);
                text(c, label(id), x + 33 + inset, y, 13, paper, 0, true);
                cairo_restore(c);
            }
        } else if (id == WEIGHT)
            dot(c, cx, y, s.width * .65 + 1, paper);
        else if (id == FOLDER || id == RETRY)
            text(c, label(id), cx, y, 13, paper);
        else
            icon(c, id, cx, y, ink);
    }
    if (app.focus == id) {
        round(c, x + 1, y - 17, w - 2, 34, 17);
        cairo_set_line_width(c, 1.5);
        color(c, paper, .85);
        cairo_stroke(c);
    }
    cairo_restore(c);
}

int menu_x() {
    auto &cell = cells[s.menu];
    return std::clamp(int((panel_width - width.goal - menu_w + cell.width.goal) / 2 + cell.left.goal), 16,
                      panel_width - menu_w - 16);
}
int rows_height() { return 46 + row_h * std::max(1, std::min(page, int(choices().size()))); }
void dropdown(cairo_t *c) {
    auto items = choices();
    int x = menu_x(), y = menu_y, h = rows_height();
    cairo_save(c);
    cairo_translate(c, 0, -10 * (1 - menu.x));
    cairo_push_group(c);
    shell(c, x, y, menu_w, h, 20);
    text(c, s.menu == WINDOW ? "Choose a window" : label(s.menu), x + 17, y + 21, 13, muted, 0, true);
    if (items.empty()) text(c, "No windows available", x + 17, y + 56, 13, paper, 0, true);
    app.scroll = std::clamp(app.scroll, 0, std::max(0, int(items.size()) - page));
    if (items.size() > page) {
        text(c,
             std::to_string(app.scroll + 1) + "–" + std::to_string(app.scroll + page) + " / " +
                 std::to_string(items.size()),
             x + menu_w - 57, y + 21, 11, muted);
    }
    for (int i = app.scroll; i < int(items.size()) && i < app.scroll + page; ++i) {
        auto &item = items[i];
        int cy = y + 38 + (i - app.scroll) * row_h + row_h / 2;
        if (app.row == i || item.checked)
            fill(c, x + 7, cy - 17, menu_w - 14, 34, 12, paper, app.row == i ? .13 : .07);
        text(c, item.label, x + 18, cy, 13, paper, menu_w - 62, true);
        if (item.checked) icon(c, COMPLETE, x + menu_w - 26, cy, mint);
    }
    cairo_pop_group_to_source(c);
    cairo_paint_with_alpha(c, std::clamp(menu.x, 0., 1.));
    cairo_restore(c);
}

gboolean draw(GtkWidget *, cairo_t *c, gpointer) {
    clear(c);
    double x = (panel_width - width.x) / 2;
    cairo_save(c);
    cairo_translate(c, 0, -14 * (1 - reveal.x));
    cairo_push_group(c);
    shell(c, x, bar_y, width.x, bar_h, bar_h / 2);
    round(c, x, bar_y, width.x, bar_h, bar_h / 2);
    cairo_clip(c);
    glint_Chip chips[20];
    auto n = glint_layout(&s, chips, 20);
    for (size_t i = 0; i < n; i++) {
        auto &b = chips[i];
        if (b.action == DIVIDER)
            render_cell(c, DIVIDER, x + b.offset, b.size);
        else
            render_cell(c, b.action, x + cells[b.action].left.x, cells[b.action].width.x);
    }
    cairo_reset_clip(c);
    cairo_pop_group_to_source(c);
    cairo_paint_with_alpha(c, std::clamp(reveal.x, 0., 1.));
    cairo_restore(c);
    if (s.menu)
        dropdown(c);
    else if (app.focus || (app.hover && now() - app.hover_time > .44)) {
        int id = app.focus ? app.focus : app.hover;
        auto title = hint(id);
        if (!title.empty()) {
            auto &cell = cells[id];
            auto layout = pango_cairo_create_layout(c);
            auto desc = pango_font_description_from_string("Sans Semi-Bold 12px");
            pango_layout_set_font_description(layout, desc);
            pango_layout_set_text(layout, title.c_str(), -1);
            int w;
            pango_layout_get_pixel_size(layout, &w, nullptr);
            pango_font_description_free(desc);
            g_object_unref(layout);
            w = std::min(350, w + 28);
            int cx =
                std::clamp(int(x + cell.left.x + cell.width.x / 2), 15 + w / 2, panel_width - 15 - w / 2);
            shell(c, cx - w / 2, menu_y, w, 28, 14);
            text(c, title, cx, menu_y + 14, 12, paper, w - 16);
        }
    } else if (s.phase == SETUP && target() && target()->handle) {
        shell(c, panel_width / 2 - 145, menu_y, 290, 32, 16);
        icon(c, WINDOW, panel_width / 2 - 125, menu_y + 16, muted);
        text(c, target()->title, panel_width / 2 - 106, menu_y + 16, 12, paper, 232, true);
    }
    return TRUE;
}

int hit(double x, double y) {
    if (y < bar_y || y > bar_y + bar_h) return 0;
    x -= (panel_width - width.x) / 2;
    for (int id : order) {
        auto &cell = cells[id];
        if (x >= cell.left.x && x < cell.left.x + cell.width.x) return id;
    }
    return 0;
}
int row(double x, double y) {
    if (!s.menu || x < menu_x() || x > menu_x() + menu_w || y < menu_y + 38) return -1;
    int i = int(y - menu_y - 38) / row_h;
    return i < page && i + app.scroll < int(choices().size()) ? i + app.scroll : -1;
}
void hover(int id, int r = -1) {
    if (app.hover == id && r == app.row) return;
    app.row = r;
    app.hover = id;
    app.focus = 0;
    app.hover_time = now();
    if (id) {
        auto name = hint(id);
        atk_object_set_name(gtk_widget_get_accessible(app.panel), name.c_str());
    }
    animate();
}
gboolean press(GtkWidget *widget, GdkEventButton *e, gpointer) {
    if (e->button != 1) return FALSE;
    int id = hit(e->x, e->y);
    int r = row(e->x, e->y);
    app.focus = 0;
    if (id == GRIP) {
        gtk_window_begin_move_drag(GTK_WINDOW(widget), 1, e->x_root, e->y_root, e->time);
    } else if (r >= 0)
        send_event(PICK, choices()[r].index);
    else if (id)
        app.pressed = id;
    else if (s.menu)
        send_event(ESCAPE);
    animate();
    return TRUE;
}
gboolean release(GtkWidget *, GdkEventButton *e, gpointer) {
    int id = hit(e->x, e->y);
    bool activate = id && id == app.pressed;
    app.pressed = 0;
    if (activate) {
        hover(0);
        send_event(id);
    }
    animate();
    return TRUE;
}

gboolean tick(GtkWidget *, GdkFrameClock *, gpointer) {
    double time = now(), dt = time - last;
    last = time;
    bool changed = width.step(dt);
    changed |= reveal.step(dt);
    changed |= menu.step(dt);
    for (int id : order) {
        auto &b = cells[id];
        b.over.goal = app.hover == id;
        b.down.goal = app.pressed == id;
        for (auto p : {&b.left, &b.width, &b.active, &b.over, &b.down})
            changed |= p->step(dt);
    }
    gtk_widget_queue_draw(app.panel);
    if (changed || s.phase == LIVE || s.phase == SAVING || s.phase == STARTING ||
        (app.hover && time - app.hover_time < .5))
        return G_SOURCE_CONTINUE;
    ticker = 0;
    return G_SOURCE_REMOVE;
}
}

Box pill_box() {
    int w = std::ceil(width.goal);
    return {(panel_width - w) / 2, bar_y, w, bar_h};
}
Box menu_box() { return {menu_x(), menu_y, menu_w, rows_height()}; }
void animate() {
    if (ticker || !app.panel) return;
    last = now() - .012;
    ticker = gtk_widget_add_tick_callback(app.panel, tick, nullptr, nullptr);
}
void refresh_panel() {
    if (!app.panel) return;
    glint_Chip items[20];
    auto n = glint_layout(&s, items, 20);
    if (!n) return;
    auto prev = order;
    order.clear();
    for (size_t i = 0; i < n; ++i) {
        auto &chip = items[i];
        int id = chip.action;
        if (id == DIVIDER) continue;
        auto &cell = cells[id];
        cell.item = chip;
        cell.left.goal = chip.offset;
        cell.width.goal = chip.size;
        cell.active.goal = chip.selected;
        if (std::find(prev.begin(), prev.end(), id) == prev.end()) {
            cell.left.x = chip.offset;
            cell.width.x = chip.size;
            cell.active.x = chip.selected;
        }
        order.push_back(id);
    }
    width.goal = items[n - 1].offset + items[n - 1].size + 6;
    reveal.goal = 1;
    menu.goal = s.menu != 0;
    if (!s.menu) menu.x = menu.v = 0;
    auto pill = pill_box();
    auto region = cairo_region_create_rectangle(&pill);
    if (s.menu) {
        Box b{menu_x(), menu_y, menu_w, rows_height()};
        cairo_region_union_rectangle(region, &b);
    }
    gtk_widget_input_shape_combine_region(app.panel, region);
    cairo_region_destroy(region);
    animate();
}
void cycle_focus(bool reverse) {
    if (s.menu) {
        int count = choices().size();
        if (!count) return;
        app.row = app.row < 0 ? (reverse ? count - 1 : 0) : (app.row + (reverse ? -1 : 1) + count) % count;
        app.scroll = std::clamp(app.scroll, app.row - page + 1, app.row);
    } else {
        vector<int> buttons;
        for (int id : order)
            if (id != GRIP && !label(id).empty()) buttons.push_back(id);
        if (buttons.empty()) return;
        auto it = std::find(buttons.begin(), buttons.end(), app.focus);
        int n = buttons.size(), i = it == buttons.end() ? (reverse ? 0 : -1) : int(it - buttons.begin());
        app.focus = buttons[(i + (reverse ? -1 : 1) + n) % n];
        atk_object_set_name(gtk_widget_get_accessible(app.panel), hint(app.focus).c_str());
    }
    animate();
}
void choose_focus() {
    if (s.menu) {
        auto rows = choices();
        if (app.row >= 0 && app.row < int(rows.size())) send_event(PICK, rows[app.row].index);
    } else
        send_event(app.focus ? app.focus : RECORD);
    app.focus = 0;
}
void setup_panel() {
    auto widget = app.panel = gtk_application_window_new(app.gtk);
    auto win = GTK_WINDOW(widget);
    gtk_window_set_title(win, "Glint");
    gtk_window_set_decorated(win, false);
    gtk_window_set_resizable(win, false);
    gtk_window_set_default_size(win, panel_width, panel_height);
    gtk_widget_set_app_paintable(widget, true);
    gtk_widget_set_visual(widget, gdk_screen_get_rgba_visual(gtk_widget_get_screen(widget)));
    if (!app.tracking) {
        gtk_layer_init_for_window(win);
        gtk_layer_set_namespace(win, "glint-controls");
        gtk_layer_set_layer(win, GTK_LAYER_SHELL_LAYER_OVERLAY);
        gtk_layer_set_anchor(win, GTK_LAYER_SHELL_EDGE_TOP, true);
        gtk_layer_set_keyboard_mode(win, GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
        auto b = output().box;
        app.panel_box = {b.x + (b.width - panel_width) / 2, b.y, panel_width, panel_height};
    }
    gtk_widget_add_events(widget, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK |
                                      GDK_LEAVE_NOTIFY_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK);
    g_signal_connect(widget, "draw", G_CALLBACK(draw), nullptr);
    g_signal_connect(widget, "button-press-event", G_CALLBACK(press), nullptr);
    g_signal_connect(widget, "button-release-event", G_CALLBACK(release), nullptr);
    g_signal_connect(widget, "motion-notify-event",
                     G_CALLBACK(+[](GtkWidget *, GdkEventMotion *e, gpointer) -> gboolean {
                         hover(hit(e->x, e->y), row(e->x, e->y));
                         return TRUE;
                     }),
                     nullptr);
    g_signal_connect(widget, "leave-notify-event",
                     G_CALLBACK(+[](GtkWidget *, GdkEventCrossing *, gpointer) -> gboolean {
                         hover(0);
                         return TRUE;
                     }),
                     nullptr);
    g_signal_connect(widget, "delete-event", G_CALLBACK(+[](GtkWidget *, GdkEvent *, gpointer) -> gboolean {
                         send_event(CLOSE);
                         return TRUE;
                     }),
                     nullptr);
    g_signal_connect(
        widget, "scroll-event", G_CALLBACK(+[](GtkWidget *, GdkEventScroll *e, gpointer) -> gboolean {
            if (!s.menu) return FALSE;
            int direction = e->direction == GDK_SCROLL_UP || e->delta_y < 0 ? -1 : 1;
            app.scroll = std::clamp(app.scroll + direction, 0, std::max(0, int(choices().size()) - page));
            app.row = row(e->x, e->y);
            animate();
            return TRUE;
        }),
        nullptr);
    gtk_widget_show(widget);
}

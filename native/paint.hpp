#pragma once
#include "app.hpp"

namespace paint {
constexpr int paper = 0xf6f6f8, muted = 0xaaaab4, coral = 0xff585e, mint = 0x65e6b7;
constexpr double pi = G_PI;
inline void color(cairo_t *c, int rgb, double a = 1) {
    cairo_set_source_rgba(c, ((rgb >> 16) & 255) / 255., ((rgb >> 8) & 255) / 255., (rgb & 255) / 255., a);
}
inline void round(cairo_t *c, double x, double y, double w, double h, double r) {
    r = std::min({r, w / 2, h / 2});
    cairo_new_sub_path(c);
    cairo_arc(c, x + w - r, y + r, r, -pi / 2, 0);
    cairo_arc(c, x + w - r, y + h - r, r, 0, pi / 2);
    cairo_arc(c, x + r, y + h - r, r, pi / 2, pi);
    cairo_arc(c, x + r, y + r, r, pi, pi * 1.5);
    cairo_close_path(c);
}
inline void fill(cairo_t *c, double x, double y, double w, double h, double r, int rgb, double a = 1) {
    round(c, x, y, w, h, r);
    color(c, rgb, a);
    cairo_fill(c);
}
inline void dot(cairo_t *c, double x, double y, double r, int rgb, double a = 1) {
    cairo_arc(c, x, y, r, 0, pi * 2);
    color(c, rgb, a);
    cairo_fill(c);
}
inline void shell(cairo_t *c, double x, double y, double w, double h, double r) {
    for (int n = 1; n <= 12; ++n)
        fill(c, x - n, y - n * .55 + 2, w + n * 2, h + n * 1.6, r + n, 0x050509, .055 * (1. - n / 13.));
    fill(c, x, y, w, h, r, 0x16161c, .99);
    round(c, x + .5, y + .5, w - 1, h - 1, r);
    auto gradient = cairo_pattern_create_linear(0, y, 0, y + h);
    cairo_pattern_add_color_stop_rgba(gradient, 0, 1, 1, 1, .22);
    cairo_pattern_add_color_stop_rgba(gradient, .45, 1, 1, 1, .085);
    cairo_pattern_add_color_stop_rgba(gradient, 1, 1, 1, 1, .04);
    cairo_set_source(c, gradient);
    cairo_set_line_width(c, 1);
    cairo_stroke(c);
    cairo_pattern_destroy(gradient);
}
inline void text(cairo_t *c, string str, double x, double y, int size, int rgb, int limit = 0,
                 bool left = false, bool mono = false) {
    auto layout = pango_cairo_create_layout(c);
    auto font = pango_font_description_new();
    pango_font_description_set_family(font, mono ? "DejaVu Sans Mono" : "Inter,Adwaita Sans,sans");
    pango_font_description_set_absolute_size(font, PANGO_SCALE * size);
    pango_font_description_set_weight(font, PANGO_WEIGHT_SEMIBOLD);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_single_paragraph_mode(layout, true);
    pango_layout_set_text(layout, str.c_str(), -1);
    if (limit) {
        pango_layout_set_width(layout, PANGO_SCALE * limit);
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    }
    int w, h;
    pango_layout_get_pixel_size(layout, &w, &h);
    color(c, rgb);
    cairo_move_to(c, std::round(x - (left ? 0 : w / 2.)), std::round(y - h / 2.));
    pango_cairo_show_layout(c, layout);
    pango_font_description_free(font);
    g_object_unref(layout);
}
inline void clear(cairo_t *c) {
    cairo_set_operator(c, CAIRO_OPERATOR_CLEAR);
    cairo_paint(c);
    cairo_set_operator(c, CAIRO_OPERATOR_OVER);
    cairo_set_line_join(c, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);
}
}
void setup_panel();
void cycle_focus(bool reverse);
void choose_focus();
Box pill_box();
Box menu_box();

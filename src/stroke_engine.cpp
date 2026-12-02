#include "stroke_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {
bool is_valid_point(float x, float y) {
    return std::isfinite(x) && std::isfinite(y);
}

float sanitize_unit(float v) {
    if (!std::isfinite(v)) return 0.0f;
    return std::clamp(v, 0.0f, 1.0f);
}

bool prepare_buffer_snapshot(const slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf,
                             int& out_w, int& out_h,
                             std::vector<slint::Rgba8Pixel>& out_baseline,
                             std::vector<float>& out_mask,
                             int& dmin_x, int& dmin_y, int& dmax_x, int& dmax_y) {
    const int w = static_cast<int>(buf.width());
    const int h = static_cast<int>(buf.height());
    if (w <= 0 || h <= 0) return false;

    const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
    const auto* src_begin = buf.begin();
    const auto* src_end = buf.end();
    if (!src_begin || src_end < src_begin ||
        static_cast<size_t>(src_end - src_begin) < count) {
        return false;
    }

    out_w = w;
    out_h = h;
    out_baseline.assign(src_begin, src_begin + count);
    out_mask.assign(count, 0.0f);

    dmin_x = w;
    dmin_y = h;
    dmax_x = -1;
    dmax_y = -1;
    return true;
}

void draw_icon_line(slint::SharedPixelBuffer<slint::Rgba8Pixel>& icon_buf,
                    float x0, float y0, float x1, float y1, float thickness) {
    const int w = static_cast<int>(icon_buf.width());
    const int h = static_cast<int>(icon_buf.height());
    auto* px = icon_buf.begin();
    const float half_t = thickness * 0.5f;

    const float min_x = std::max(0.0f, std::floor(std::min(x0, x1) - half_t - 1.0f));
    const float max_x = std::min(static_cast<float>(w - 1), std::ceil(std::max(x0, x1) + half_t + 1.0f));
    const float min_y = std::max(0.0f, std::floor(std::min(y0, y1) - half_t - 1.0f));
    const float max_y = std::min(static_cast<float>(h - 1), std::ceil(std::max(y0, y1) + half_t + 1.0f));

    const float vx = x1 - x0;
    const float vy = y1 - y0;
    const float len_sq = vx * vx + vy * vy;

    for (int y = static_cast<int>(min_y); y <= static_cast<int>(max_y); ++y) {
        for (int x = static_cast<int>(min_x); x <= static_cast<int>(max_x); ++x) {
            const float wx = (static_cast<float>(x) + 0.5f) - x0;
            const float wy = (static_cast<float>(y) + 0.5f) - y0;
            float t = (len_sq > 0.0001f) ? ((wx * vx + wy * vy) / len_sq) : 0.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            const float proj_x = x0 + t * vx;
            const float proj_y = y0 + t * vy;
            const float dist = std::hypot((static_cast<float>(x) + 0.5f) - proj_x,
                                          (static_cast<float>(y) + 0.5f) - proj_y);
            if (dist <= half_t) {
                const float cov = std::clamp((half_t + 0.5f - dist), 0.0f, 1.0f);
                auto& dst = px[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
                const uint8_t alpha = static_cast<uint8_t>(std::clamp(cov * 255.0f, 0.0f, 255.0f));
                if (alpha > dst.a) {
                    dst.r = 255; dst.g = 255; dst.b = 255; dst.a = alpha;
                }
            }
        }
    }
}

void draw_icon_poly(slint::SharedPixelBuffer<slint::Rgba8Pixel>& icon_buf,
                    const std::vector<StrokeEngine::Point2D>& pts,
                    bool closed, float thickness) {
    if (pts.size() < 2) return;
    for (size_t i = 1; i < pts.size(); ++i) {
        draw_icon_line(icon_buf, pts[i - 1].x, pts[i - 1].y, pts[i].x, pts[i].y, thickness);
    }
    if (closed) {
        draw_icon_line(icon_buf, pts.back().x, pts.back().y, pts.front().x, pts.front().y, thickness);
    }
}
} // namespace

std::shared_ptr<slint::VectorModel<slint::Image>> StrokeEngine::build_shape_icons(int icon_size) {
    const int sz = std::max(12, icon_size);
    const float pad = static_cast<float>(sz) * 0.18f;
    const float x0 = pad;
    const float y0 = pad;
    const float x1 = static_cast<float>(sz) - pad;
    const float y1 = static_cast<float>(sz) - pad;
    const float cx = static_cast<float>(sz) * 0.5f;
    const float cy = static_cast<float>(sz) * 0.5f;
    const float rx = (x1 - x0) * 0.5f;
    const float ry = (y1 - y0) * 0.5f;
    const float thick = std::max(1.4f, static_cast<float>(sz) * 0.085f);

    std::vector<slint::Image> icons;
    icons.reserve(6);

    for (int shape = 0; shape < 6; ++shape) {
        slint::SharedPixelBuffer<slint::Rgba8Pixel> buf(static_cast<uint32_t>(sz), static_cast<uint32_t>(sz));
        std::fill(buf.begin(), buf.end(), slint::Rgba8Pixel{0, 0, 0, 0});

        switch (shape) {
        case 0: draw_icon_line(buf, x0, y1, x1, y0, thick); break;
        case 1: draw_icon_poly(buf, {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, true, thick); break;
        case 2: {
            constexpr int segs = 48;
            std::vector<Point2D> pts;
            pts.reserve(segs);
            for (int i = 0; i < segs; ++i) {
                const float theta = (6.2831853f * static_cast<float>(i)) / static_cast<float>(segs);
                pts.push_back({cx + rx * std::cos(theta), cy + ry * std::sin(theta)});
            }
            draw_icon_poly(buf, pts, true, thick);
            break;
        }
        case 3: draw_icon_poly(buf, {{cx, y0}, {x1, y1}, {x0, y1}}, true, thick); break;
        case 4: draw_icon_poly(buf, {{cx, y0}, {x1, cy}, {cx, y1}, {x0, cy}}, true, thick); break;
        case 5: {
            constexpr int total_verts = 10;
            constexpr float kPi = 3.14159265f;
            std::vector<Point2D> pts;
            pts.reserve(total_verts);
            for (int i = 0; i < total_verts; ++i) {
                const float scale = ((i % 2) == 0) ? 1.0f : 0.45f;
                const float angle = -kPi * 0.5f + (kPi * static_cast<float>(i)) / 5.0f;
                pts.push_back({cx + rx * scale * std::cos(angle), cy + ry * scale * std::sin(angle)});
            }
            draw_icon_poly(buf, pts, true, thick);
            break;
        }
        }
        icons.push_back(slint::Image(buf));
    }
    return std::make_shared<slint::VectorModel<slint::Image>>(icons);
}

void StrokeEngine::begin_stroke(const slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf, float x, float y) {
    end_stroke();
    end_shape();
    if (!is_valid_point(x, y)) return;
    if (!prepare_buffer_snapshot(buf, width, height, baseline, stroke_mask,
                                 dirty_min_x, dirty_min_y, dirty_max_x, dirty_max_y)) {
        width = 0; height = 0; return;
    }
    active = true; last_x = x; last_y = y;
}

void StrokeEngine::stamp_dab(float cx, float cy, const BrushSettings& brush) {
    if ((!active && !shape_active) || width <= 0 || height <= 0 || !is_valid_point(cx, cy)) return;
    const bool crisp_pixel = (brush.type == 2);
    const float px_center = crisp_pixel ? (std::floor(cx) + 0.5f) : cx;
    const float py_center = crisp_pixel ? (std::floor(cy) + 0.5f) : cy;
    const float radius = crisp_pixel ? std::max(0.5f, static_cast<float>(brush.size) * 0.5f)
                                     : std::clamp(static_cast<float>(brush.size) * 0.5f, 0.5f, 2048.0f);
    const float r_sq = radius * radius;
    const float hardness = crisp_pixel ? 1.0f : sanitize_unit(static_cast<float>(brush.hardness) / 100.0f);

    const int min_x = std::max(0, static_cast<int>(std::floor(px_center - radius)));
    const int max_x = std::min(width - 1, static_cast<int>(std::ceil(px_center + radius)));
    const int min_y = std::max(0, static_cast<int>(std::floor(py_center - radius)));
    const int max_y = std::min(height - 1, static_cast<int>(std::ceil(py_center + radius)));

    if (min_x > max_x || min_y > max_y) return;

    dirty_min_x = std::min(dirty_min_x, min_x);
    dirty_min_y = std::min(dirty_min_y, min_y);
    dirty_max_x = std::max(dirty_max_x, max_x);
    dirty_max_y = std::max(dirty_max_y, max_y);

    for (int y = min_y; y <= max_y; ++y) {
        for (int x = min_x; x <= max_x; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) - px_center;
            const float dy = (static_cast<float>(y) + 0.5f) - py_center;
            float falloff = 0.0f;
            if (brush.type == 1) {
                const float chebyshev = std::max(std::abs(dx), std::abs(dy));
                if (chebyshev <= radius) {
                    falloff = 1.0f;
                    if (hardness < 1.0f) {
                        const float norm_d = chebyshev / radius;
                        if (norm_d > hardness) {
                            const float t = std::clamp((norm_d - hardness) / (1.0f - hardness), 0.0f, 1.0f);
                            falloff = 1.0f - (t * t * (3.0f - 2.0f * t));
                        }
                    }
                }
            } else {
                const float dist_sq = dx * dx + dy * dy;
                if (dist_sq <= r_sq) {
                    falloff = 1.0f;
                    if (hardness < 1.0f) {
                        const float norm_dist = std::sqrt(dist_sq) / radius;
                        if (norm_dist > hardness) {
                            const float t = std::clamp((norm_dist - hardness) / (1.0f - hardness), 0.0f, 1.0f);
                            falloff = 1.0f - (t * t * (3.0f - 2.0f * t));
                        }
                    }
                }
            }
            if (falloff > 0.0f) {
                const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);
                stroke_mask[idx] = std::max(stroke_mask[idx], falloff);
            }
        }
    }
}

void StrokeEngine::draw_segment(float x0, float y0, float x1, float y1, const BrushSettings& brush) {
    if ((!active && !shape_active) || width <= 0 || height <= 0) return;
    const float dx = x1 - x0;
    const float dy = y1 - y0;
    const float dist = std::hypot(dx, dy);
    const float step = (brush.type == 2) ? 0.5f : std::max(1.0f, static_cast<float>(brush.size) * 0.25f);
    const int steps = std::clamp(static_cast<int>(std::ceil(dist / step)), 1, 4096);
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        stamp_dab(x0 + dx * t, y0 + dy * t, brush);
    }
}

void StrokeEngine::composite_onto(slint::SharedPixelBuffer<slint::Rgba8Pixel>& target, const BrushSettings& brush) const {
    if ((!active && !shape_active) || width <= 0 || height <= 0 || dirty_min_x > dirty_max_x) return;
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    auto* dst_pixels = target.begin();
    const float opacity = sanitize_unit(brush.opacity / 100.0f);
    const float src_r = static_cast<float>(brush.color.red());
    const float src_g = static_cast<float>(brush.color.green());
    const float src_b = static_cast<float>(brush.color.blue());

    for (int y = std::clamp(dirty_min_y, 0, height - 1); y <= std::clamp(dirty_max_y, 0, height - 1); ++y) {
        for (int x = std::clamp(dirty_min_x, 0, width - 1); x <= std::clamp(dirty_max_x, 0, width - 1); ++x) {
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x);
            const float alpha = stroke_mask[idx] * opacity;
            if (!(alpha > 0.0f)) continue;
            const auto& base = baseline[idx];
            auto& dst = dst_pixels[idx];
            dst.r = static_cast<uint8_t>(std::clamp(src_r * alpha + base.r * (1.0f - alpha), 0.0f, 255.0f));
            dst.g = static_cast<uint8_t>(std::clamp(src_g * alpha + base.g * (1.0f - alpha), 0.0f, 255.0f));
            dst.b = static_cast<uint8_t>(std::clamp(src_b * alpha + base.b * (1.0f - alpha), 0.0f, 255.0f));
            dst.a = 255;
        }
    }
}

void StrokeEngine::end_stroke() {
    active = false;
    if (!shape_active) { baseline.clear(); stroke_mask.clear(); width = 0; height = 0; }
    dirty_min_x = 0; dirty_min_y = 0; dirty_max_x = -1; dirty_max_y = -1;
}

void StrokeEngine::begin_shape(const slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf, float x, float y) {
    end_stroke(); end_shape();
    if (!is_valid_point(x, y)) return;
    if (!prepare_buffer_snapshot(buf, width, height, baseline, stroke_mask, dirty_min_x, dirty_min_y, dirty_max_x, dirty_max_y)) {
        width = 0; height = 0; return;
    }
    shape_active = true; shape_start_x = x; shape_start_y = y;
}

void StrokeEngine::stroke_polyline(const std::vector<Point2D>& pts, bool closed, const BrushSettings& brush) {
    if (pts.size() < 2) return;
    for (size_t i = 1; i < pts.size(); ++i) {
        draw_segment(pts[i - 1].x, pts[i - 1].y, pts[i].x, pts[i].y, brush);
    }
    if (closed) {
        draw_segment(pts.back().x, pts.back().y, pts.front().x, pts.front().y, brush);
    }
}

void StrokeEngine::update_shape(slint::SharedPixelBuffer<slint::Rgba8Pixel>& target, float x, float y, const BrushSettings& brush, int shape_type) {
    if (!shape_active || width <= 0 || height <= 0 || !is_valid_point(x, y)) return;
    const size_t count = static_cast<size_t>(width) * static_cast<size_t>(height);
    auto* dst_pixels = target.begin();

    if (dirty_min_x <= dirty_max_x && dirty_min_y <= dirty_max_y) {
        for (int py = std::clamp(dirty_min_y, 0, height - 1); py <= std::clamp(dirty_max_y, 0, height - 1); ++py) {
            for (int px = std::clamp(dirty_min_x, 0, width - 1); px <= std::clamp(dirty_max_x, 0, width - 1); ++px) {
                const size_t idx = static_cast<size_t>(py) * static_cast<size_t>(width) + static_cast<size_t>(px);
                dst_pixels[idx] = baseline[idx];
                stroke_mask[idx] = 0.0f;
            }
        }
    }
    dirty_min_x = width; dirty_min_y = height; dirty_max_x = -1; dirty_max_y = -1;

    const float x0 = shape_start_x, y0 = shape_start_y, x1 = x, y1 = y;
    const float min_x = std::min(x0, x1), max_x = std::max(x0, x1);
    const float min_y = std::min(y0, y1), max_y = std::max(y0, y1);
    const float cx = (min_x + max_x) * 0.5f, cy = (min_y + max_y) * 0.5f;
    const float rx = (max_x - min_x) * 0.5f, ry = (max_y - min_y) * 0.5f;

    switch (shape_type) {
    case 0: stroke_polyline({{x0, y0}, {x1, y1}}, false, brush); break;
    case 1: stroke_polyline({{min_x, min_y}, {max_x, min_y}, {max_x, max_y}, {min_x, max_y}}, true, brush); break;
    case 2: {
        const int segs = std::clamp(static_cast<int>(std::ceil((rx + ry) * 1.5f)), 16, 256);
        std::vector<Point2D> pts; pts.reserve(segs);
        for (int i = 0; i < segs; ++i) {
            const float theta = (6.2831853f * static_cast<float>(i)) / static_cast<float>(segs);
            pts.push_back({cx + rx * std::cos(theta), cy + ry * std::sin(theta)});
        }
        stroke_polyline(pts, true, brush);
        break;
    }
    case 3: stroke_polyline({{cx, min_y}, {max_x, max_y}, {min_x, max_y}}, true, brush); break;
    case 4: stroke_polyline({{cx, min_y}, {max_x, cy}, {cx, max_y}, {min_x, cy}}, true, brush); break;
    case 5: {
        std::vector<Point2D> pts; pts.reserve(10);
        for (int i = 0; i < 10; ++i) {
            const bool outer = (i % 2) == 0;
            const float scale = outer ? 1.0f : 0.45f;
            const float angle = -3.14159265f * 0.5f + (3.14159265f * static_cast<float>(i)) / 5.0f;
            pts.push_back({cx + rx * scale * std::cos(angle), cy + ry * scale * std::sin(angle)});
        }
        stroke_polyline(pts, true, brush);
        break;
    }
    default: stroke_polyline({{min_x, min_y}, {max_x, min_y}, {max_x, max_y}, {min_x, max_y}}, true, brush); break;
    }
    composite_onto(target, brush);
}

void StrokeEngine::end_shape() {
    shape_active = false;
    if (!active) { baseline.clear(); stroke_mask.clear(); width = 0; height = 0; }
    dirty_min_x = 0; dirty_min_y = 0; dirty_max_x = -1; dirty_max_y = -1;
}
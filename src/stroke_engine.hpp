#pragma once

#include "app-window.h"
#include <cstddef>
#include <memory>
#include <vector>

struct StrokeEngine {
    struct Point2D {
        float x = 0.0f;
        float y = 0.0f;
    };

    int width = 0;
    int height = 0;

    std::vector<slint::Rgba8Pixel> baseline;
    std::vector<float> stroke_mask;

    int dirty_min_x = 0;
    int dirty_min_y = 0;
    int dirty_max_x = -1;
    int dirty_max_y = -1;

    bool active = false;
    bool shape_active = false;
    float last_x = 0.0f;
    float last_y = 0.0f;
    float shape_start_x = 0.0f;
    float shape_start_y = 0.0f;

    void begin_stroke(const slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf, float x, float y);
    void stamp_dab(float cx, float cy, const BrushSettings& brush);
    void draw_segment(float x0, float y0, float x1, float y1, const BrushSettings& brush);
    void composite_onto(slint::SharedPixelBuffer<slint::Rgba8Pixel>& target,
                        const BrushSettings& brush) const;
    void end_stroke();

    void begin_shape(const slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf, float x, float y);
    void update_shape(slint::SharedPixelBuffer<slint::Rgba8Pixel>& target,
                      float x, float y, const BrushSettings& brush, int shape_type);
    void end_shape();

    static std::shared_ptr<slint::VectorModel<slint::Image>> build_shape_icons(int icon_size = 24);

private:
    void stroke_polyline(const std::vector<Point2D>& pts, bool closed, const BrushSettings& brush);
};
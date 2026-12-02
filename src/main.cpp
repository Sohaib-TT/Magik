#if defined(_WIN32) && defined(_MSC_VER)
#pragma comment(linker, "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup")
#pragma comment(lib, "comdlg32.lib")
#endif

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include "app-window.h"
#include "embedded_icon.hpp"
#include "stroke_engine.hpp"

#if defined(_WIN32)
#include <windows.h>
#include <commdlg.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr size_t kMaxHistory = 40;

bool is_valid_coord(float x, float y) {
    return std::isfinite(x) && std::isfinite(y);
}

bool load_embedded_icon(slint::Image& out_image) {
    int width = 0;
    int height = 0;
    int channels = 0;

    unsigned char* raw = stbi_load_from_memory(
        kEmbeddedIconPng,
        static_cast<int>(kEmbeddedIconPngSize),
        &width,
        &height,
        &channels,
        4
    );

    if (!raw || width <= 0 || height <= 0) {
        if (raw) {
            stbi_image_free(raw);
        }
        return false;
    }

    auto buffer = std::make_shared<slint::SharedPixelBuffer<slint::Rgba8Pixel>>(
        static_cast<uint32_t>(width),
        static_cast<uint32_t>(height)
    );

    const size_t byte_count = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
    std::memcpy(buffer->begin(), raw, byte_count);
    stbi_image_free(raw);

    out_image = slint::Image(*buffer);
    return true;
}

#if defined(_WIN32)
std::string wide_to_utf8(const wchar_t* wstr) {
    if (!wstr || wstr[0] == L'\0') return "";
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wstr, -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return "";
    std::string out(static_cast<size_t>(needed - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr, -1, out.data(), needed, nullptr, nullptr);
    return out;
}

std::string pick_save_png_path(HWND owner) {
    wchar_t file_buf[MAX_PATH] = L"painting.png";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"PNG Image (*.png)\0*.png\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (!GetSaveFileNameW(&ofn)) return "";
    return wide_to_utf8(file_buf);
}

std::string pick_open_png_path(HWND owner) {
    wchar_t file_buf[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"PNG Image (*.png)\0*.png\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

    if (!GetOpenFileNameW(&ofn)) return "";
    return wide_to_utf8(file_buf);
}
#endif

void show_status(AppWindow& ui, const std::string& msg) {
    ui.set_status_message(slint::SharedString(msg));
    ui.set_show_status(true);
}

void push_undo_snapshot(std::vector<std::vector<slint::Rgba8Pixel>>& undo_stack,
                        std::vector<std::vector<slint::Rgba8Pixel>>& redo_stack,
                        const slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf) {
    const size_t count = static_cast<size_t>(buf.width()) * static_cast<size_t>(buf.height());
    if (count == 0 || !buf.begin() || !buf.end()) return;
    if (undo_stack.size() >= kMaxHistory) {
        undo_stack.erase(undo_stack.begin());
    }
    undo_stack.emplace_back(buf.begin(), buf.begin() + count);
    redo_stack.clear();
}

void pick_color_at(const slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf,
                   float x, float y, const slint::ComponentHandle<AppWindow>& ui) {
    if (!is_valid_coord(x, y)) return;
    const int w = static_cast<int>(buf.width());
    const int h = static_cast<int>(buf.height());
    if (w <= 0 || h <= 0) return;
    const int px = std::clamp(static_cast<int>(std::floor(x)), 0, w - 1);
    const int py = std::clamp(static_cast<int>(std::floor(y)), 0, h - 1);
    const auto pixel = buf.begin()[static_cast<size_t>(py) * static_cast<size_t>(w) + static_cast<size_t>(px)];

    auto brush = ui->get_brush();
    brush.color = slint::Color::from_rgb_uint8(pixel.r, pixel.g, pixel.b);
    ui->set_brush(brush);
}

bool flood_fill(slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf,
                float x, float y, slint::Color fill_color) {
    if (!is_valid_coord(x, y)) return false;
    const int w = static_cast<int>(buf.width());
    const int h = static_cast<int>(buf.height());
    const int sx = static_cast<int>(std::floor(x));
    const int sy = static_cast<int>(std::floor(y));
    if (w <= 0 || h <= 0 || sx < 0 || sx >= w || sy < 0 || sy >= h) return false;

    const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
    auto* pixels = buf.begin();
    if (!pixels) return false;

    const slint::Rgba8Pixel target = pixels[static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(sx)];
    const slint::Rgba8Pixel replacement{
        fill_color.red(), fill_color.green(), fill_color.blue(), fill_color.alpha()
    };

    if (target.r == replacement.r && target.g == replacement.g &&
        target.b == replacement.b && target.a == replacement.a) {
        return false;
    }

    std::vector<uint8_t> visited(count, 0);
    std::vector<std::pair<int, int>> stack;
    stack.reserve(1024);

    stack.emplace_back(sx, sy);
    visited[static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(sx)] = 1;

    while (!stack.empty()) {
        const auto [cx, cy] = stack.back();
        stack.pop_back();

        pixels[static_cast<size_t>(cy) * static_cast<size_t>(w) + static_cast<size_t>(cx)] = replacement;

        constexpr int dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto& d : dirs) {
            const int nx = cx + d[0];
            const int ny = cy + d[1];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;

            const size_t nidx = static_cast<size_t>(ny) * static_cast<size_t>(w) + static_cast<size_t>(nx);
            if (visited[nidx]) continue;

            const auto& p = pixels[nidx];
            if (p.r == target.r && p.g == target.g && p.b == target.b && p.a == target.a) {
                visited[nidx] = 1;
                stack.emplace_back(nx, ny);
            }
        }
    }
    return true;
}

void refresh_canvas_image(const slint::ComponentHandle<AppWindow>& ui,
                          const slint::SharedPixelBuffer<slint::Rgba8Pixel>& buf) {
    auto doc = ui->get_doc();
    doc.image = slint::Image(buf);
    ui->set_doc(doc);
}
} // namespace

#ifdef __ANDROID__
extern "C" void slint_main()
#else
int main(int argc, char **argv)
#endif
{
    auto ui = AppWindow::create();

    slint::Image app_icon;
    if (load_embedded_icon(app_icon)) {
        ui->set_window_icon(app_icon);
    }

    ui->set_shape_icons(StrokeEngine::build_shape_icons(24));

    auto engine = std::make_shared<StrokeEngine>();
    auto undo_stack = std::make_shared<std::vector<std::vector<slint::Rgba8Pixel>>>();
    auto redo_stack = std::make_shared<std::vector<std::vector<slint::Rgba8Pixel>>>();
    auto current_file_path = std::make_shared<std::string>("");

    const int init_w = 500;
    const int init_h = 500;
    auto buffer = std::make_shared<slint::SharedPixelBuffer<slint::Rgba8Pixel>>(init_w, init_h);
    std::fill(buffer->begin(), buffer->end(), slint::Rgba8Pixel{255, 255, 255, 255});

    {
        auto doc = ui->get_doc();
        doc.width = static_cast<float>(init_w);
        doc.height = static_cast<float>(init_h);
        doc.image = slint::Image(*buffer);
        ui->set_doc(doc);
    }

    auto ui_weak = slint::ComponentWeakHandle(ui);

    auto write_png = [buffer](const std::string& path) -> bool {
        if (path.empty() || buffer->width() == 0 || buffer->height() == 0 || !buffer->begin()) {
            return false;
        }
        return stbi_write_png(
                   path.c_str(),
                   static_cast<int>(buffer->width()),
                   static_cast<int>(buffer->height()),
                   4,
                   buffer->begin(),
                   static_cast<int>(buffer->width()) * 4) != 0;
    };

    // File: New (Triggers modal dialog)
    ui->on_new([ui_weak]() {
        if (auto locked_ui = ui_weak.lock()) {
            (*locked_ui)->set_show_new_dialog(true);
        }
    });

    // Custom Canvas Creation from Dialog
    ui->on_create_custom_canvas([buffer, undo_stack, redo_stack, current_file_path, ui_weak](int w, int h) {
        auto locked_ui = ui_weak.lock();
        if (!locked_ui || w <= 0 || h <= 0) return;

        *buffer = slint::SharedPixelBuffer<slint::Rgba8Pixel>(
            static_cast<uint32_t>(w), static_cast<uint32_t>(h));
        std::fill(buffer->begin(), buffer->end(), slint::Rgba8Pixel{255, 255, 255, 255});

        undo_stack->clear();
        redo_stack->clear();
        *current_file_path = "";

        auto doc = (*locked_ui)->get_doc();
        doc.width = static_cast<float>(w);
        doc.height = static_cast<float>(h);
        doc.image = slint::Image(*buffer);
        (*locked_ui)->set_doc(doc);

        show_status(**locked_ui, "Created " + std::to_string(w) + "x" + std::to_string(h) + " canvas");
    });

    auto save_as_action = [current_file_path, write_png, ui_weak]() {
#if defined(_WIN32)
        const std::string chosen = pick_save_png_path(nullptr);
#else
        const std::string chosen = "painting.png";
#endif
        if (chosen.empty()) {
            if (auto locked_ui = ui_weak.lock()) {
                show_status(**locked_ui, "Save As cancelled");
            }
            return;
        }

        const bool ok = write_png(chosen);
        if (ok) {
            *current_file_path = chosen;
        }
        if (auto locked_ui = ui_weak.lock()) {
            if (ok) {
                show_status(**locked_ui, "Saved to: " + chosen);
            } else {
                show_status(**locked_ui, "Failed to save to: " + chosen);
            }
        }
    };

    // File: Save
    ui->on_save([current_file_path, write_png, save_as_action, ui_weak]() {
        if (current_file_path->empty()) {
            save_as_action();
            return;
        }
        const bool ok = write_png(*current_file_path);
        if (auto locked_ui = ui_weak.lock()) {
            if (ok) {
                show_status(**locked_ui, "Saved: " + *current_file_path);
            } else {
                show_status(**locked_ui, "Failed to save: " + *current_file_path);
            }
        }
    });

    // File: Save As (always lets the user pick a path)
    ui->on_saveas(save_as_action);

    // File: Open
    ui->on_open([buffer, undo_stack, redo_stack, current_file_path, ui_weak]() {
#if defined(_WIN32)
        const std::string filepath = pick_open_png_path(nullptr);
#else
        const std::string filepath = "painting.png";
#endif
        if (filepath.empty()) return;

        int img_w = 0, img_h = 0, channels = 0;
        unsigned char* img_data = stbi_load(filepath.c_str(), &img_w, &img_h, &channels, 4);
        if (!img_data || img_w <= 0 || img_h <= 0) {
            if (img_data) stbi_image_free(img_data);
            if (auto locked_ui = ui_weak.lock()) {
                show_status(**locked_ui, "Failed to open: " + filepath);
            }
            return;
        }

        *buffer = slint::SharedPixelBuffer<slint::Rgba8Pixel>(
            static_cast<uint32_t>(img_w), static_cast<uint32_t>(img_h));
        auto* dst = buffer->begin();
        const size_t pixel_count = static_cast<size_t>(img_w) * static_cast<size_t>(img_h);
        for (size_t i = 0; i < pixel_count; ++i) {
            dst[i].r = img_data[i * 4 + 0];
            dst[i].g = img_data[i * 4 + 1];
            dst[i].b = img_data[i * 4 + 2];
            dst[i].a = img_data[i * 4 + 3];
        }
        stbi_image_free(img_data);

        *current_file_path = filepath;
        undo_stack->clear();
        redo_stack->clear();

        if (auto locked_ui = ui_weak.lock()) {
            auto doc = (*locked_ui)->get_doc();
            doc.width = static_cast<float>(img_w);
            doc.height = static_cast<float>(img_h);
            doc.image = slint::Image(*buffer);
            (*locked_ui)->set_doc(doc);

            show_status(**locked_ui, "Opened: " + filepath);
        }
    });

    // Undo Callback
    ui->on_undo([buffer, undo_stack, redo_stack, ui_weak]() {
        auto locked_ui = ui_weak.lock();
        if (!locked_ui || undo_stack->empty()) return;

        const size_t count = static_cast<size_t>(buffer->width()) * static_cast<size_t>(buffer->height());
        if (redo_stack->size() >= kMaxHistory) redo_stack->erase(redo_stack->begin());
        redo_stack->emplace_back(buffer->begin(), buffer->begin() + count);

        auto prev = std::move(undo_stack->back());
        undo_stack->pop_back();
        std::copy(prev.begin(), prev.end(), buffer->begin());
        refresh_canvas_image(*locked_ui, *buffer);
    });

    // Redo Callback
    ui->on_redo([buffer, undo_stack, redo_stack, ui_weak]() {
        auto locked_ui = ui_weak.lock();
        if (!locked_ui || redo_stack->empty()) return;

        const size_t count = static_cast<size_t>(buffer->width()) * static_cast<size_t>(buffer->height());
        if (undo_stack->size() >= kMaxHistory) undo_stack->erase(undo_stack->begin());
        undo_stack->emplace_back(buffer->begin(), buffer->begin() + count);

        auto next = std::move(redo_stack->back());
        redo_stack->pop_back();
        std::copy(next.begin(), next.end(), buffer->begin());
        refresh_canvas_image(*locked_ui, *buffer);
    });

    // Canvas Down
    ui->on_canvas_down([buffer, engine, undo_stack, redo_stack, ui_weak](
                           float x, float y, slint::SharedString mode,
                           BrushSettings brush, int shape_type) {
        auto locked_ui = ui_weak.lock();
        if (!locked_ui || !is_valid_coord(x, y)) return;

        if (mode == "brush") {
            push_undo_snapshot(*undo_stack, *redo_stack, *buffer);
            engine->begin_stroke(*buffer, x, y);
            engine->stamp_dab(x, y, brush);
            engine->composite_onto(*buffer, brush);
            refresh_canvas_image(*locked_ui, *buffer);
        } else if (mode == "colorpicker") {
            pick_color_at(*buffer, x, y, *locked_ui);
        } else if (mode == "bucket") {
            push_undo_snapshot(*undo_stack, *redo_stack, *buffer);
            if (flood_fill(*buffer, x, y, brush.color)) {
                refresh_canvas_image(*locked_ui, *buffer);
            } else {
                undo_stack->pop_back();
            }
        } else if (mode == "customshapes") {
            push_undo_snapshot(*undo_stack, *redo_stack, *buffer);
            engine->begin_shape(*buffer, x, y);
            engine->update_shape(*buffer, x, y, brush, shape_type);
            refresh_canvas_image(*locked_ui, *buffer);
        }
    });

    // Canvas Move
    ui->on_canvas_move([buffer, engine, ui_weak](
                           float x, float y, slint::SharedString mode,
                           BrushSettings brush, int shape_type) {
        auto locked_ui = ui_weak.lock();
        if (!locked_ui || !is_valid_coord(x, y)) return;

        if (mode == "brush" && engine->active) {
            engine->draw_segment(engine->last_x, engine->last_y, x, y, brush);
            engine->last_x = x; engine->last_y = y;
            engine->composite_onto(*buffer, brush);
            refresh_canvas_image(*locked_ui, *buffer);
        } else if (mode == "colorpicker") {
            pick_color_at(*buffer, x, y, *locked_ui);
        } else if (mode == "customshapes" && engine->shape_active) {
            engine->update_shape(*buffer, x, y, brush, shape_type);
            refresh_canvas_image(*locked_ui, *buffer);
        }
    });

    // Canvas Up
    ui->on_canvas_up([engine](slint::SharedString mode, BrushSettings, int) {
        if (mode == "brush") engine->end_stroke();
        else if (mode == "customshapes") engine->end_shape();
        else { engine->end_stroke(); engine->end_shape(); }
    });

    slint::invoke_from_event_loop([ui]() {
        ui->window().set_maximized(true);
    });

    ui->run();
    return 0;
}
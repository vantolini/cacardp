#include "ascii_renderer.h"
#include <iostream>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <sys/stat.h>
#include <map>
#include <chrono>

ASCIIRenderer::ASCIIRenderer()
    : canvas_(nullptr), display_(nullptr), dither_(nullptr), canvas_width_(0), canvas_height_(0),
      zoom_factor_(1.0f), pan_offset_x_(0), pan_offset_y_(0), scaled_width_(0), scaled_height_(0),
      ocr_extractor_(std::make_unique<OCRTextExtractor>()), ocr_enabled_(false), ocr_fullscreen_cache_(),
      ocr_cache_fb_width_(0), ocr_cache_fb_height_(0),
      skip_background_(false), background_color_(0), color_format_("auto"),
      debug_frames_(false), verbose_logging_(false), debug_dir_("debug_frames"), frame_counter_(0) {
}

ASCIIRenderer::~ASCIIRenderer() {
    cleanup();
}

bool ASCIIRenderer::initialize(int width, int height) {
    cleanup();

    canvas_width_ = width;
    canvas_height_ = height;

    display_ = caca_create_display(NULL);
    if (!display_) {
        std::cerr << "Failed to create caca display" << std::endl;
        return false;
    }

    canvas_ = caca_get_canvas(display_);
    if (!canvas_) {
        std::cerr << "Failed to get canvas from display" << std::endl;
        caca_free_display(display_);
        display_ = nullptr;
        return false;
    }

    canvas_width_ = caca_get_canvas_width(canvas_);
    canvas_height_ = caca_get_canvas_height(canvas_);

    std::cerr << "Libcaca canvas size: " << canvas_width_ << "x" << canvas_height_ << std::endl;

    caca_set_display_title(display_, "cacardp - ASCII RDP Client");

    dither_ = nullptr;

    logToFile("ASCII Renderer initialized with native caca display - Canvas: " +
              std::to_string(canvas_width_) + "x" + std::to_string(canvas_height_));

    return true;
}

void ASCIIRenderer::cleanup() {
    std::cerr << "ASCIIRenderer::cleanup() called" << std::endl;

    if (dither_) {
        std::cerr << "  Freeing dither" << std::endl;
        caca_free_dither(dither_);
        dither_ = nullptr;
    }
    
    canvas_ = nullptr;

    if (display_) {
        std::cerr << "  Freeing display at " << (void*)display_ << std::endl;
        caca_free_display(display_);
        display_ = nullptr;
        std::cerr << "  Display freed successfully" << std::endl;
    }
    std::cerr << "ASCIIRenderer::cleanup() finished" << std::endl;
}

void ASCIIRenderer::renderBitmap(const uint8_t* framebuffer, int fb_width, int fb_height, int stride) {
    if (!canvas_ || !framebuffer) {
        return;
    }

    static int last_fb_width = 0;
    static int last_fb_height = 0;
    static int last_stride = 0;
    static float last_zoom = 1.0f;

    bool zoom_changed = (zoom_factor_ != 1.0f) != (last_zoom != 1.0f);
    bool dims_changed = fb_width != last_fb_width || fb_height != last_fb_height || stride != last_stride;

    if (!dither_ || dims_changed || zoom_changed) {
        if (dither_) {
            caca_free_dither(dither_);
            dither_ = nullptr;
        }

        if (zoom_factor_ == 1.0f) {
            std::cerr << "Creating dither for " << fb_width << "x" << fb_height << " framebuffer (stride=" << stride << ")" << std::endl;

            if (color_format_ == "BGR") {
                dither_ = caca_create_dither(32, fb_width, fb_height, stride,
                                             0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000);
            } else {
                dither_ = caca_create_dither(32, fb_width, fb_height, stride,
                                             0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000);
            }

            if (!dither_) {
                std::cerr << "Failed to recreate dither!" << std::endl;
                return;
            }

            caca_set_dither_charset(dither_, " .,:;o*#@");
        }

        last_fb_width = fb_width;
        last_fb_height = fb_height;
        last_stride = stride;
        last_zoom = zoom_factor_;
    }

    if (verbose_logging_) {
        logFrameInfo(framebuffer, fb_width, fb_height, stride);
    }

    if (debug_frames_) {
        std::stringstream ss;
        ss << debug_dir_ << "/frame_" << std::setfill('0') << std::setw(6) << frame_counter_++ << ".ppm";
        saveBitmapDebug(framebuffer, fb_width, fb_height, stride, ss.str());
    }

    static bool format_detected = false;
    if (!format_detected && color_format_ == "auto") {
        setColorFormat("BGR");
        format_detected = true;
        logToFile("Color format auto-detected: BGR (BGRA32)");
    }

    if (skip_background_) {
        background_color_ = detectBackgroundColor(framebuffer, fb_width, fb_height, stride);
    }

    caca_set_color_ansi(canvas_, CACA_LIGHTGRAY, CACA_BLACK);
    caca_clear_canvas(canvas_);

    static int dither_count = 0;
    if (dither_count++ < 3) {
        std::cerr << "About to dither frame " << dither_count << " - First 10 pixels:" << std::endl;
        for (int i = 0; i < 10; i++) {
            const uint8_t* p = framebuffer + (i * 4);
            std::cerr << "  [" << (int)p[0] << "," << (int)p[1] << "," << (int)p[2] << "," << (int)p[3] << "]" << std::endl;
        }
        std::cerr << "Canvas size: " << canvas_width_ << "x" << canvas_height_ << std::endl;
        std::cerr << "FB size: " << fb_width << "x" << fb_height << ", stride: " << stride << std::endl;
    }

    static int caca_save_count = 0;
    if (debug_frames_ && caca_save_count < 3) {
        std::stringstream ss;
        ss << debug_dir_ << "/caca_input_" << caca_save_count++ << ".ppm";
        saveBitmapDebug(framebuffer, fb_width, fb_height, stride, ss.str());
        std::cerr << "Saved buffer being passed to caca: " << ss.str() << std::endl;
    }

    if (zoom_factor_ != 1.0f) {
        int viewport_width = static_cast<int>(fb_width / zoom_factor_);
        int viewport_height = static_cast<int>(fb_height / zoom_factor_);

        int max_pan_x = std::max(0, fb_width - viewport_width);
        int max_pan_y = std::max(0, fb_height - viewport_height);
        pan_offset_x_ = std::max(0, std::min(pan_offset_x_, max_pan_x));
        pan_offset_y_ = std::max(0, std::min(pan_offset_y_, max_pan_y));

        if (!scaled_buffer_ || viewport_width != scaled_width_ || viewport_height != scaled_height_) {
            scaled_width_ = viewport_width;
            scaled_height_ = viewport_height;
            scaled_buffer_ = std::make_unique<uint8_t[]>(viewport_width * viewport_height * 4);
        }

        for (int y = 0; y < viewport_height; y++) {
            const uint8_t* src_row = framebuffer + ((pan_offset_y_ + y) * stride) + (pan_offset_x_ * 4);
            uint8_t* dst_row = scaled_buffer_.get() + (y * viewport_width * 4);
            memcpy(dst_row, src_row, viewport_width * 4);
        }

        if (dither_) {
            caca_free_dither(dither_);
        }

        int viewport_stride = viewport_width * 4;
        if (color_format_ == "BGR") {
            dither_ = caca_create_dither(32, viewport_width, viewport_height, viewport_stride,
                                         0x00ff0000, 0x0000ff00, 0x000000ff, 0xff000000);
        } else {
            dither_ = caca_create_dither(32, viewport_width, viewport_height, viewport_stride,
                                         0x000000ff, 0x0000ff00, 0x00ff0000, 0xff000000);
        }

        if (dither_) {
            caca_set_dither_charset(dither_, " .,:;o*#@");
        }

        caca_dither_bitmap(canvas_, 0, 0, canvas_width_, canvas_height_,
                          dither_, scaled_buffer_.get());
    } else if (skip_background_) {
        int buffer_size = fb_width * fb_height * 4;
        std::unique_ptr<uint8_t[]> masked_buffer = std::make_unique<uint8_t[]>(buffer_size);

        for (int y = 0; y < fb_height; ++y) {
            for (int x = 0; x < fb_width; ++x) {
                const uint8_t* src_pixel = framebuffer + (y * stride) + (x * 4);
                uint8_t* dst_pixel = masked_buffer.get() + (y * fb_width * 4) + (x * 4);

                if (isBackgroundPixel(src_pixel, background_color_)) {
                    dst_pixel[0] = 0; // R
                    dst_pixel[1] = 0; // G
                    dst_pixel[2] = 0; // B
                    dst_pixel[3] = 255; // A
                } else {
                    dst_pixel[0] = src_pixel[0]; // R
                    dst_pixel[1] = src_pixel[1]; // G
                    dst_pixel[2] = src_pixel[2]; // B
                    dst_pixel[3] = src_pixel[3]; // A
                }
            }
        }

        caca_dither_bitmap(canvas_, 0, 0, canvas_width_, canvas_height_,
                          dither_, masked_buffer.get());
    } else {
        caca_dither_bitmap(canvas_, 0, 0, canvas_width_, canvas_height_,
                          dither_, framebuffer);
    }

    if (ocr_enabled_) {
        static int ocr_frame_skip = 0;
        static int zoom_ocr_skip = 0;
        static std::vector<TextRegion> zoom_ocr_cache;
        static float last_zoom_level = 1.0f;
        static int last_pan_x = 0;
        static int last_pan_y = 0;

        bool need_ocr_refresh = ocr_fullscreen_cache_.empty() ||
                                ocr_cache_fb_width_ != fb_width ||
                                ocr_cache_fb_height_ != fb_height;

        if (need_ocr_refresh || (ocr_frame_skip++ % 30 == 0)) {
            logToFile("Running OCR on full framebuffer: " + std::to_string(fb_width) + "x" + std::to_string(fb_height));

            ocr_fullscreen_cache_ = ocr_extractor_->extractText(framebuffer, fb_width, fb_height, stride);
            ocr_cache_fb_width_ = fb_width;
            ocr_cache_fb_height_ = fb_height;

            logToFile("OCR: Found " + std::to_string(ocr_fullscreen_cache_.size()) + " text regions in full framebuffer");

            for (size_t i = 0; i < std::min(ocr_fullscreen_cache_.size(), (size_t)5); i++) {
                const auto& r = ocr_fullscreen_cache_[i];
                logToFile("  [" + std::to_string(i) + "] '" + r.text + "' at fb(" +
                         std::to_string(r.x) + "," + std::to_string(r.y) + ")");
            }
        }

        if (zoom_factor_ >= 2.0f && scaled_buffer_) {
            bool zoom_changed = std::abs(zoom_factor_ - last_zoom_level) > 0.5f;
            bool pan_changed = std::abs(pan_offset_x_ - last_pan_x) > 50 ||
                              std::abs(pan_offset_y_ - last_pan_y) > 50;

            if (zoom_changed || pan_changed || (zoom_ocr_skip++ % 20 == 0)) {
                int viewport_width = static_cast<int>(fb_width / zoom_factor_);
                int viewport_height = static_cast<int>(fb_height / zoom_factor_);

                logToFile("High-res OCR pass on viewport: " + std::to_string(viewport_width) + "x" + std::to_string(viewport_height) +
                         " at zoom " + std::to_string(zoom_factor_) + "x");

                zoom_ocr_cache = ocr_extractor_->extractText(scaled_buffer_.get(), viewport_width, viewport_height, viewport_width * 4);

                for (auto& region : zoom_ocr_cache) {
                    region.x += pan_offset_x_;
                    region.y += pan_offset_y_;
                }

                logToFile("High-res OCR: Found " + std::to_string(zoom_ocr_cache.size()) + " additional text regions");

                last_zoom_level = zoom_factor_;
                last_pan_x = pan_offset_x_;
                last_pan_y = pan_offset_y_;
            }
        } else {
            if (!zoom_ocr_cache.empty()) {
                zoom_ocr_cache.clear();
                logToFile("Cleared high-res OCR cache (zoom < 2x)");
            }
        }

        if ((!ocr_fullscreen_cache_.empty() || !zoom_ocr_cache.empty()) && canvas_) {
            uint32_t old_attr = caca_get_attr(canvas_, 0, 0);

            int viewport_left = pan_offset_x_;
            int viewport_top = pan_offset_y_;
            int viewport_right, viewport_bottom;

            if (zoom_factor_ != 1.0f) {
                int viewport_width = static_cast<int>(fb_width / zoom_factor_);
                int viewport_height = static_cast<int>(fb_height / zoom_factor_);
                viewport_right = viewport_left + viewport_width;
                viewport_bottom = viewport_top + viewport_height;
            } else {
                viewport_right = fb_width;
                viewport_bottom = fb_height;
            }

            std::vector<TextRegion> combined_regions;

            for (const auto& region : ocr_fullscreen_cache_) {
                combined_regions.push_back(region);
            }

            for (const auto& region : zoom_ocr_cache) {
                combined_regions.push_back(region);
            }

            for (const auto& region : combined_regions) {
                if (region.x + region.width < viewport_left || region.x > viewport_right ||
                    region.y + region.height < viewport_top || region.y > viewport_bottom) {
                    continue;
                }

                int fb_x_relative = region.x - viewport_left;
                int fb_y_relative = region.y - viewport_top;

                float scale_x, scale_y;
                if (zoom_factor_ != 1.0f) {
                    int viewport_width = static_cast<int>(fb_width / zoom_factor_);
                    int viewport_height = static_cast<int>(fb_height / zoom_factor_);
                    scale_x = static_cast<float>(canvas_width_) / viewport_width;
                    scale_y = static_cast<float>(canvas_height_) / viewport_height;
                } else {
                    scale_x = static_cast<float>(canvas_width_) / fb_width;
                    scale_y = static_cast<float>(canvas_height_) / fb_height;
                }

                int canvas_x = static_cast<int>(fb_x_relative * scale_x);
                int canvas_y = static_cast<int>(fb_y_relative * scale_y);

                if (canvas_x >= 0 && canvas_x < canvas_width_ &&
                    canvas_y >= 0 && canvas_y < canvas_height_) {

                    int text_len = region.text.length();
                    for (int i = 0; i < text_len && (canvas_x + i) < canvas_width_; i++) {
                        caca_set_color_ansi(canvas_, CACA_BLACK, CACA_BLACK);
                        caca_put_char(canvas_, canvas_x + i, canvas_y, ' ');
                    }

                    caca_set_color_ansi(canvas_, CACA_WHITE, CACA_BLACK);
                    caca_put_str(canvas_, canvas_x, canvas_y, region.text.c_str());
                }
            }

            caca_set_attr(canvas_, old_attr);
        }
    }

    refreshDisplay();
}

void ASCIIRenderer::refreshDisplay() {
    if (display_) {
        caca_refresh_display(display_);
    }
}

int ASCIIRenderer::getEvent(int timeout_ms) {
    if (!display_) {
        return -1;
    }

    caca_event_t ev;
    if (caca_get_event(display_, CACA_EVENT_KEY_PRESS, &ev, timeout_ms) > 0) {
        return caca_get_event_key_ch(&ev);
    }

    return -1;
}

bool ASCIIRenderer::getFullEvent(caca_event_t* ev, int timeout_ms) {
    if (!display_ || !ev) {
        return false;
    }

    int mask = CACA_EVENT_KEY_PRESS | CACA_EVENT_KEY_RELEASE |
               CACA_EVENT_MOUSE_PRESS | CACA_EVENT_MOUSE_RELEASE |
               CACA_EVENT_MOUSE_MOTION;

    return caca_get_event(display_, mask, ev, timeout_ms) > 0;
}

const char* ASCIIRenderer::getTextBuffer() const {
    if (!canvas_) {
        return nullptr;
    }

    int width = caca_get_canvas_width(canvas_);
    int height = caca_get_canvas_height(canvas_);

    if (width <= 0 || height <= 0) {
        return nullptr;
    }

    int buffer_size = width * height + height + 1;
    
    try {
        text_buffer_.resize(buffer_size);
        
        char* text_ptr = text_buffer_.data();
        int pos = 0;

        logToFile("Building text buffer manually - size: " + std::to_string(width) + "x" + std::to_string(height));

        static bool logged_chars = false;
        if (!logged_chars && verbose_logging_) {
            logToFile("First 20 canvas characters:");
            for (int i = 0; i < 20 && i < width * height; i++) {
                int x = i % width;
                int y = i / width;
                uint32_t ch = caca_get_char(canvas_, x, y);
                char buf[100];
                sprintf(buf, "  char[%d,%d] = 0x%x ('%c')", x, y, ch, (ch >= 32 && ch < 127) ? (char)ch : '?');
                logToFile(buf);
            }
            logged_chars = true;
        }

        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                if (x >= 0 && y >= 0 && x < width && y < height) {
                    uint32_t ch = caca_get_char(canvas_, x, y);
                    if (ch == 0 || ch > 127) {
                        text_ptr[pos++] = ' ';
                    } else {
                        text_ptr[pos++] = static_cast<char>(ch);
                    }
                } else {
                    text_ptr[pos++] = ' ';
                }
            }
            if (y < height - 1) {
                text_ptr[pos++] = '\n';
            }
        }
        text_ptr[pos] = '\0';

        logToFile("Text buffer created successfully, length: " + std::to_string(pos));
        return text_buffer_.data();
    } catch (...) {
        logToFile("Exception caught in getTextBuffer, cleaning up");
        text_buffer_.clear();
        return nullptr;
    }
}

const uint32_t* ASCIIRenderer::getColorBuffer() const {
    if (!canvas_) return nullptr;
    return caca_get_canvas_attrs(canvas_);
}

int ASCIIRenderer::getWidth() const {
    if (!canvas_) return 0;
    return caca_get_canvas_width(canvas_);
}

int ASCIIRenderer::getHeight() const {
    if (!canvas_) return 0;
    return caca_get_canvas_height(canvas_);
}

void ASCIIRenderer::setZoom(float zoom_factor) {
    zoom_factor_ = std::max(0.1f, std::min(5.0f, zoom_factor));
}

void ASCIIRenderer::scaleFramebuffer(const uint8_t* src, int src_width, int src_height, int stride) {
    int viewport_width = static_cast<int>(canvas_width_ / zoom_factor_);
    int viewport_height = static_cast<int>(canvas_height_ / zoom_factor_);

    int max_pan_x = std::max(0, src_width - viewport_width);
    int max_pan_y = std::max(0, src_height - viewport_height);
    pan_offset_x_ = std::max(0, std::min(pan_offset_x_, max_pan_x));
    pan_offset_y_ = std::max(0, std::min(pan_offset_y_, max_pan_y));

    if (canvas_width_ != scaled_width_ || canvas_height_ != scaled_height_) {
        scaled_width_ = canvas_width_;
        scaled_height_ = canvas_height_;
        scaled_buffer_ = std::make_unique<uint8_t[]>(scaled_width_ * scaled_height_ * 4);
    }

    for (int y = 0; y < scaled_height_; ++y) {
        for (int x = 0; x < scaled_width_; ++x) {
            int src_x = pan_offset_x_ + static_cast<int>(x / zoom_factor_);
            int src_y = pan_offset_y_ + static_cast<int>(y / zoom_factor_);

            src_x = std::max(0, std::min(src_x, src_width - 1));
            src_y = std::max(0, std::min(src_y, src_height - 1));

            const uint8_t* src_pixel = src + (src_y * stride) + (src_x * 4);
            uint8_t* dst_pixel = scaled_buffer_.get() + (y * scaled_width_ * 4) + (x * 4);

            if (skip_background_ && isBackgroundPixel(src_pixel, background_color_)) {
                dst_pixel[0] = 0; // R
                dst_pixel[1] = 0; // G
                dst_pixel[2] = 0; // B
                dst_pixel[3] = 255; // A
            } else {
                dst_pixel[0] = src_pixel[0]; // R
                dst_pixel[1] = src_pixel[1]; // G
                dst_pixel[2] = src_pixel[2]; // B
                dst_pixel[3] = src_pixel[3]; // A
            }
        }
    }
}

void ASCIIRenderer::setPanOffset(int x, int y) {
    pan_offset_x_ = x;
    pan_offset_y_ = y;
}

void ASCIIRenderer::adjustPanOffset(int dx, int dy) {
    pan_offset_x_ += dx;
    pan_offset_y_ += dy;
}

void ASCIIRenderer::canvasToFramebuffer(int canvas_x, int canvas_y, int& fb_x, int& fb_y, int fb_width, int fb_height) const {
    if (zoom_factor_ != 1.0f) {
        int viewport_width = static_cast<int>(fb_width / zoom_factor_);
        int viewport_height = static_cast<int>(fb_height / zoom_factor_);

        float viewport_x = (canvas_x * viewport_width) / static_cast<float>(canvas_width_);
        float viewport_y = (canvas_y * viewport_height) / static_cast<float>(canvas_height_);

        fb_x = static_cast<int>(viewport_x) + pan_offset_x_;
        fb_y = static_cast<int>(viewport_y) + pan_offset_y_;
    } else {
        fb_x = static_cast<int>((canvas_x * fb_width) / static_cast<float>(canvas_width_));
        fb_y = static_cast<int>((canvas_y * fb_height) / static_cast<float>(canvas_height_));
    }

    fb_x = std::max(0, std::min(fb_x, fb_width - 1));
    fb_y = std::max(0, std::min(fb_y, fb_height - 1));
}

void ASCIIRenderer::enableOCR(bool enable) {
    if (enable) {
        if (!ocr_extractor_->isAvailable()) {
            std::cerr << "ERROR: OCR not available - Tesseract was not found during compilation" << std::endl;
            std::cerr << "To enable OCR support:" << std::endl;
            std::cerr << "  1. Install Tesseract: sudo apt install tesseract-ocr libtesseract-dev libleptonica-dev" << std::endl;
            std::cerr << "  2. Reconfigure: cd build && cmake .." << std::endl;
            std::cerr << "  3. Rebuild: make" << std::endl;
            ocr_enabled_ = false;
            return;
        }
        if (!ocr_enabled_) {
            if (ocr_extractor_->initialize()) {
                ocr_enabled_ = true;
                std::cerr << "OCR text extraction enabled" << std::endl;
            } else {
                std::cerr << "ERROR: Failed to initialize OCR" << std::endl;
                ocr_enabled_ = false;
            }
        }
    } else {
        ocr_enabled_ = false;
        ocr_fullscreen_cache_.clear();
        ocr_cache_fb_width_ = 0;
        ocr_cache_fb_height_ = 0;
        std::cerr << "OCR text extraction disabled" << std::endl;
    }
}

void ASCIIRenderer::enableFrameDebugging(bool enable, const std::string& debug_dir) {
    debug_frames_ = enable;
    debug_dir_ = debug_dir;
    frame_counter_ = 0;

    if (enable) {
        mkdir(debug_dir.c_str(), 0755);
        logToFile("Frame debugging enabled. Frames will be saved to: " + debug_dir);
    }
}

void ASCIIRenderer::saveBitmapDebug(const uint8_t* framebuffer, int width, int height, int stride, const std::string& filename) {
    if (!framebuffer) return;

    static bool first_save = true;
    if (first_save) {
        std::cerr << "saveBitmapDebug - First 10 pixels of framebuffer:" << std::endl;
        for (int i = 0; i < 10; i++) {
            const uint8_t* p = framebuffer + (i * 4);
            std::cerr << "  Pixel " << i << ": [" << (int)p[0] << "," << (int)p[1] << "," << (int)p[2] << "," << (int)p[3] << "]" << std::endl;
        }
        first_save = false;
    }

    std::ofstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        std::cerr << "Failed to open debug file: " << filename << std::endl;
        return;
    }

    file << "P6\n" << width << " " << height << "\n255\n";

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const uint8_t* pixel = framebuffer + (y * stride) + (x * 4);
            uint8_t rgb[3] = { pixel[2], pixel[1], pixel[0] }; // R=pixel[2], G=pixel[1], B=pixel[0]
            file.write(reinterpret_cast<const char*>(rgb), 3);
        }
    }

    file.close();
}

void ASCIIRenderer::logFrameInfo(const uint8_t* framebuffer, int width, int height, int stride) {
    static bool logged = false;
    if (!logged && verbose_logging_) {
        logToFile("Framebuffer: " + std::to_string(width) + "x" + std::to_string(height) +
                 ", Canvas: " + std::to_string(canvas_width_) + "x" + std::to_string(canvas_height_));
        logged = true;
    }
}

uint32_t ASCIIRenderer::detectBackgroundColor(const uint8_t* framebuffer, int width, int height, int stride) {
    std::map<uint32_t, int> color_counts;

    int sample_size = std::min(50, std::min(width/4, height/4));

    for (int corner = 0; corner < 4; ++corner) {
        int start_x = (corner % 2) ? (width - sample_size) : 0;
        int start_y = (corner / 2) ? (height - sample_size) : 0;

        for (int y = start_y; y < start_y + sample_size; ++y) {
            for (int x = start_x; x < start_x + sample_size; ++x) {
                const uint8_t* pixel = framebuffer + (y * stride) + (x * 4);
                uint32_t color = (pixel[0] << 16) | (pixel[1] << 8) | pixel[2]; // RGB only
                color_counts[color]++;
            }
        }
    }

    uint32_t most_common_color = 0;
    int max_count = 0;
    for (const auto& pair : color_counts) {
        if (pair.second > max_count) {
            max_count = pair.second;
            most_common_color = pair.first;
        }
    }

    if (verbose_logging_) {
        uint8_t r = (most_common_color >> 16) & 0xFF;
        uint8_t g = (most_common_color >> 8) & 0xFF;
        uint8_t b = most_common_color & 0xFF;
        logToFile("Detected background color: RGB(" + std::to_string((int)r) + "," +
                 std::to_string((int)g) + "," + std::to_string((int)b) + ")");
    }

    return most_common_color;
}

bool ASCIIRenderer::isBackgroundPixel(const uint8_t* pixel, uint32_t bg_color, int threshold) {
    uint32_t pixel_color = (pixel[0] << 16) | (pixel[1] << 8) | pixel[2];

    uint8_t bg_r = (bg_color >> 16) & 0xFF;
    uint8_t bg_g = (bg_color >> 8) & 0xFF;
    uint8_t bg_b = bg_color & 0xFF;

    int diff_r = abs((int)pixel[0] - (int)bg_r);
    int diff_g = abs((int)pixel[1] - (int)bg_g);
    int diff_b = abs((int)pixel[2] - (int)bg_b);

    int color_distance = diff_r + diff_g + diff_b;
    return color_distance <= threshold;
}

void ASCIIRenderer::enableVerboseLogging(bool enable) {
    verbose_logging_ = enable;
    if (enable) {
        debug_log_.open("cacardp.log", std::ios::out | std::ios::trunc);
        if (debug_log_.is_open()) {
            auto now = std::chrono::system_clock::now();
            auto time_t = std::chrono::system_clock::to_time_t(now);
            debug_log_ << "=== Debug session started at " << std::ctime(&time_t) << std::endl;
        }
    } else if (debug_log_.is_open()) {
        debug_log_.close();
    }
}

void ASCIIRenderer::logToFile(const std::string& message) const {
    if (verbose_logging_ && debug_log_.is_open()) {
        const_cast<std::ofstream&>(debug_log_) << message << std::endl;
        const_cast<std::ofstream&>(debug_log_).flush(); // Ensure immediate write
    }
}

void ASCIIRenderer::setColorFormat(const std::string& format) {
    color_format_ = format;

    logToFile("Color format set to: " + format + " (dither will be recreated on next render)");
}
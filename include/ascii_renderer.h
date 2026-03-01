#pragma once

#include <caca.h>
#include <memory>
#include <string>
#include <vector>
#include <fstream>

#include "ocr_text_extractor.h"

class ASCIIRenderer {
public:
    ASCIIRenderer();
    ~ASCIIRenderer();

    bool initialize(int width, int height);
    void cleanup();

    void renderBitmap(const uint8_t* framebuffer, int fb_width, int fb_height, int stride);
    void refreshDisplay();  // Refresh the caca display
    int getEvent(int timeout_ms);  // Get keyboard/mouse event from caca display
    bool getFullEvent(caca_event_t* ev, int timeout_ms);  // Get any event with full details

    const char* getTextBuffer() const;
    const uint32_t* getColorBuffer() const;
    caca_display_t* getDisplay() const { return display_; }

    int getWidth() const;
    int getHeight() const;

    void setZoom(float zoom_factor);
    float getZoom() const { return zoom_factor_; }

    // Panning controls
    void setPanOffset(int x, int y);
    void adjustPanOffset(int dx, int dy);
    void getPanOffset(int& x, int& y) const { x = pan_offset_x_; y = pan_offset_y_; }
    void resetPan() { pan_offset_x_ = 0; pan_offset_y_ = 0; }

    // Coordinate transformation for mouse events
    void canvasToFramebuffer(int canvas_x, int canvas_y, int& fb_x, int& fb_y, int fb_width, int fb_height) const;

    // OCR functions
    void enableOCR(bool enable);

    // Background rendering control
    void setSkipBackground(bool skip) { skip_background_ = skip; }

    // Debug functions
    void enableFrameDebugging(bool enable, const std::string& debug_dir = "debug_frames");
    void saveBitmapDebug(const uint8_t* framebuffer, int width, int height, int stride, const std::string& filename);
    void enableVerboseLogging(bool enable);
    void logToFile(const std::string& message) const;
    void setColorFormat(const std::string& format); // "RGB", "BGR", "auto"

private:
    caca_canvas_t* canvas_;
    caca_display_t* display_;  // Native libcaca display
    caca_dither_t* dither_;

    int canvas_width_;
    int canvas_height_;
    float zoom_factor_;
    int pan_offset_x_;
    int pan_offset_y_;

    std::unique_ptr<uint8_t[]> scaled_buffer_;
    int scaled_width_;
    int scaled_height_;

    mutable std::vector<char> text_buffer_;


    // OCR members
    std::unique_ptr<OCRTextExtractor> ocr_extractor_;
    bool ocr_enabled_;
    std::vector<TextRegion> ocr_fullscreen_cache_;  // OCR results for entire framebuffer (absolute coordinates)
    int ocr_cache_fb_width_;  // Track framebuffer dimensions for cache invalidation
    int ocr_cache_fb_height_;

    // Background control members
    bool skip_background_;
    uint32_t background_color_;

    // Color format members
    std::string color_format_;

    // Debug members
    bool debug_frames_;
    bool verbose_logging_;
    std::string debug_dir_;
    int frame_counter_;
    std::ofstream debug_log_;

    void scaleFramebuffer(const uint8_t* src, int src_width, int src_height, int stride);
    void logFrameInfo(const uint8_t* framebuffer, int width, int height, int stride);
    uint32_t detectBackgroundColor(const uint8_t* framebuffer, int width, int height, int stride);
    bool isBackgroundPixel(const uint8_t* pixel, uint32_t bg_color, int threshold = 30);
};
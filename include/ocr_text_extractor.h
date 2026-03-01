#pragma once

#include <string>
#include <vector>
#include <memory>

#ifdef HAVE_TESSERACT
#include <tesseract/baseapi.h>
#include <leptonica/allheaders.h>
#endif

struct TextRegion {
    int x, y, width, height;
    std::string text;
    float confidence;
};

class OCRTextExtractor {
public:
    OCRTextExtractor();
    ~OCRTextExtractor();

    bool initialize();
    void cleanup();

    std::vector<TextRegion> extractText(const uint8_t* framebuffer, int width, int height, int stride);
    bool isAvailable() const;

private:
#ifdef HAVE_TESSERACT
    std::unique_ptr<tesseract::TessBaseAPI> tesseract_api_;
    // Forward declare PixDeleter and PixPtr to avoid including allheaders.h in header if possible, 
    // but since we already include it, we can just use a using alias if defined there.
    // However, since PixDeleter is defined in cpp, let's just use auto-deduced or define it here if we must.
    // Safer to just use PixPtr via a forward declaration or include.
    // Let's use std::unique_ptr<PIX, std::function<void(PIX*)>> for simplicity in header? 
    // No, let's define the alias here since we included leptionica/allheaders.h
    struct PixDeleter { void operator()(PIX* p) const { pixDestroy(&p); } };
    using PixPtr = std::unique_ptr<PIX, PixDeleter>;
    
    PixPtr createPixFromFramebuffer(const uint8_t* framebuffer, int width, int height, int stride);
#endif
    bool initialized_;
};
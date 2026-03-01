#include "ocr_text_extractor.h"
#include <iostream>
#include <cstring>

OCRTextExtractor::OCRTextExtractor() : initialized_(false) {
#ifdef HAVE_TESSERACT
    tesseract_api_ = std::make_unique<tesseract::TessBaseAPI>();
#endif
}

OCRTextExtractor::~OCRTextExtractor() {
    cleanup();
}

bool OCRTextExtractor::initialize() {
#ifdef HAVE_TESSERACT
    if (initialized_) return true;

    // Initialize Tesseract with English language data (for character shapes, not language rules)
    if (tesseract_api_->Init(nullptr, "eng") != 0) {
        std::cerr << "Failed to initialize Tesseract OCR" << std::endl;
        return false;
    }

    // PSM_SPARSE: Find as much text as possible in no particular order
    // Perfect for desktop icons with labels scattered around
    tesseract_api_->SetPageSegMode(tesseract::PSM_SPARSE_TEXT);

    // Improve accuracy for UI text
    tesseract_api_->SetVariable("tessedit_char_blacklist", "");  // No blacklist
    tesseract_api_->SetVariable("classify_bln_numeric_mode", "0");  // Not just numbers

    // Disable dictionary for UI text (buttons, labels, filenames often aren't real words)
    tesseract_api_->SetVariable("load_system_dawg", "0");
    tesseract_api_->SetVariable("load_freq_dawg", "0");
    tesseract_api_->SetVariable("load_unambig_dawg", "0");
    tesseract_api_->SetVariable("load_punc_dawg", "0");
    tesseract_api_->SetVariable("load_number_dawg", "0");
    tesseract_api_->SetVariable("load_bigram_dawg", "0");

    // Better for clean rendered text (not scanned documents)
    tesseract_api_->SetVariable("edges_use_new_outline_complexity", "0");

    // Font hints for common Windows UI fonts
    // Windows typically uses: Segoe UI, Tahoma, Arial, Consolas, Calibri
    tesseract_api_->SetVariable("font_type", "sans-serif");  // Most Windows UI uses sans-serif
    tesseract_api_->SetVariable("textord_min_xheight", "10");  // Minimum character height (Windows UI is usually 11-14px)

    // Improve accuracy for clean, rendered text (not handwriting or scanned documents)
    tesseract_api_->SetVariable("tessedit_enable_doc_dict", "0");  // No document dictionary
    tesseract_api_->SetVariable("classify_enable_learning", "0");  // Don't adapt during recognition
    tesseract_api_->SetVariable("classify_enable_adaptive_matcher", "1");  // But use adaptive matcher for better accuracy

    initialized_ = true;
    std::cerr << "OCR Text Extractor initialized successfully" << std::endl;
    return true;
#else
    std::cerr << "ERROR: OCR support not compiled in - Tesseract libraries not found during build" << std::endl;
    std::cerr << "To enable OCR, install: sudo apt install tesseract-ocr libtesseract-dev libleptonica-dev" << std::endl;
    std::cerr << "Then reconfigure and rebuild: cd build && cmake .. && make" << std::endl;
    return false;
#endif
}

void OCRTextExtractor::cleanup() {
#ifdef HAVE_TESSERACT
    if (initialized_) {
        tesseract_api_->End();
        initialized_ = false;
    }
#endif
}

bool OCRTextExtractor::isAvailable() const {
#ifdef HAVE_TESSERACT
    return true;
#else
    return false;
#endif
}

std::vector<TextRegion> OCRTextExtractor::extractText(const uint8_t* framebuffer, int width, int height, int stride) {
    std::vector<TextRegion> regions;

#ifdef HAVE_TESSERACT
    if (!initialized_) {
        std::cerr << "OCR: Not initialized" << std::endl;
        return regions;
    }

    if (!framebuffer) {
        return regions;
    }

    // Create PIX from framebuffer
    PixPtr pix = createPixFromFramebuffer(framebuffer, width, height, stride);
    if (!pix) {
        return regions;
    }

    // Set image for OCR
    tesseract_api_->SetImage(pix.get());

    // Recognize the image
    if (tesseract_api_->Recognize(nullptr) != 0) {
        std::cerr << "OCR: Recognize() failed" << std::endl;
        return regions;
    }

    // Get text with bounding boxes - iterate at TEXTLINE level to get complete labels
    tesseract::ResultIterator* ri = tesseract_api_->GetIterator();
    tesseract::PageIteratorLevel level = tesseract::RIL_TEXTLINE;  // Full lines instead of individual words

    if (ri != nullptr) {
        int line_count = 0;
        do {
            const char* line = ri->GetUTF8Text(level);
            float conf = ri->Confidence(level);
            line_count++;

            if (line != nullptr) {
                int x1, y1, x2, y2;
                ri->BoundingBox(level, &x1, &y1, &x2, &y2);

                // IMPORTANT: Coordinates are in upscaled (2x) space, scale back to original
                // We upscale by 2x at line 220 for better OCR, so divide by 2 here
                TextRegion region;
                region.x = x1 / 2;
                region.y = y1 / 2;
                region.width = (x2 - x1) / 2;
                region.height = (y2 - y1) / 2;
                region.text = line;
                region.confidence = conf;

                // Trim whitespace from text
                std::string trimmed = region.text;
                trimmed.erase(0, trimmed.find_first_not_of(" \t\n\r\f\v"));
                trimmed.erase(trimmed.find_last_not_of(" \t\n\r\f\v") + 1);
                region.text = trimmed;

                // Keep all non-empty text, regardless of size or confidence
                if (!region.text.empty()) {
                    regions.push_back(region);
                }
            }

            delete[] line;
        } while (ri->Next(level));

        if (regions.size() > 0) {
            std::cerr << "OCR: Extracted " << regions.size() << " text lines from " << line_count << " total" << std::endl;
        }
        delete ri;
    }

    // Clean up
    // pix is a unique_ptr, so it destroys itself
#endif

    return regions;
}

#ifdef HAVE_TESSERACT
OCRTextExtractor::PixPtr OCRTextExtractor::createPixFromFramebuffer(const uint8_t* framebuffer, int width, int height, int stride) {
    // Create a PIX structure for Tesseract
    PIX* raw_pix = pixCreate(width, height, 32);
    if (!raw_pix) {
        return nullptr;
    }
    PixPtr pix(raw_pix);

    // Copy framebuffer data to PIX
    uint32_t* data = pixGetData(pix.get());
    int wpl = pixGetWpl(pix.get());

    for (int y = 0; y < height; ++y) {
        const uint8_t* src_row = framebuffer + (y * stride);
        uint32_t* dst_row = data + (y * wpl);

        for (int x = 0; x < width; ++x) {
            const uint8_t* src_pixel = src_row + (x * 4);

            // FreeRDP uses BGRA32 format: B at byte 0, G at byte 1, R at byte 2, A at byte 3
            // Leptonica expects RGBA in big-endian 32-bit format
            uint32_t pixel = (src_pixel[2] << 24) |  // R (from byte 2)
                            (src_pixel[1] << 16) |   // G (from byte 1)
                            (src_pixel[0] << 8) |    // B (from byte 0)
                            0xFF;                    // A (opaque)

            dst_row[x] = pixel;
        }
    }

    // Preprocess image for better OCR accuracy
    PixPtr processed = std::move(pix);

    // Debug: Save original image
    static int save_count = 0;
    if (save_count < 3) {
        char filename[64];
        snprintf(filename, sizeof(filename), "/tmp/ocr_debug_%d_original.png", save_count);
        pixWrite(filename, processed.get(), IFF_PNG);
        std::cerr << "OCR: Saved original image to " << filename << std::endl;
    }

    // 1. Convert to grayscale first (required for many preprocessing operations)
    PIX* grayscale = pixConvertRGBToGray(processed.get(), 0.3f, 0.59f, 0.11f);  // Standard luminance weights
    if (grayscale) {
        processed.reset(grayscale);
    }

    // Debug: Save grayscale
    if (save_count < 3) {
        char filename[64];
        snprintf(filename, sizeof(filename), "/tmp/ocr_debug_%d_grayscale.png", save_count);
        pixWrite(filename, processed.get(), IFF_PNG);
        std::cerr << "OCR: Saved grayscale image to " << filename << std::endl;
    }

    // 2. Upscale 2x - OCR works much better on larger text
    PIX* upscaled = pixScale(processed.get(), 2.0, 2.0);
    if (upscaled) {
        processed.reset(upscaled);
    }

    // 3. Sharpen to improve edge definition (now works on grayscale)
    PIX* sharpened = pixUnsharpMaskingGray(processed.get(), 5, 2.5);
    if (sharpened) {
        processed.reset(sharpened);
    }

    // 4. Adaptive binarization (converts to black text on white background)
    // Use smaller tiles (300x300) to handle varying backgrounds (e.g., desktop wallpaper behind icons)
    PIX* threshold = nullptr;
    PIX* binary = nullptr;
    if (pixOtsuAdaptiveThreshold(processed.get(), 300, 300, 0, 0, 0.1, &threshold, &binary) == 0) {
        if (binary) {
            processed.reset(binary);
        }
        if (threshold) {
            pixDestroy(&threshold);  // Don't need the threshold map
        }
    } else {
        // Fallback: simple Sauvola local thresholding if adaptive Otsu fails
        // Better for text on varying backgrounds
        PIX* sauvola_thresh = nullptr;
        PIX* simple_binary = nullptr;
        if (pixSauvolaBinarizeTiled(processed.get(), 15, 0.34, 1, 1, &sauvola_thresh, &simple_binary) == 0) {
            if (simple_binary) {
                processed.reset(simple_binary);
            }
            if (sauvola_thresh) {
                pixDestroy(&sauvola_thresh);
            }
        }
    }

    // Debug: Save final preprocessed image
    if (save_count < 3) {
        char filename[64];
        snprintf(filename, sizeof(filename), "/tmp/ocr_debug_%d_final.png", save_count);
        pixWrite(filename, processed.get(), IFF_PNG);
        std::cerr << "OCR: Saved final preprocessed image to " << filename << std::endl;
        save_count++;
    }

    return processed;
}
#endif
#pragma once

class ZoomManager {
public:
    ZoomManager(float initial_zoom = 1.0f);

    void zoomIn(float step = 0.25f);
    void zoomOut(float step = 0.25f);
    void resetZoom();

    float getZoom() const { return zoom_level_; }
    void setZoom(float zoom);

    static constexpr float MIN_ZOOM = 1.0f;  // Don't allow zoom out (causes mosaic effect)
    static constexpr float MAX_ZOOM = 20.0f; // Allow more zoom in

private:
    float zoom_level_;
    float initial_zoom_;

    void clampZoom();
};
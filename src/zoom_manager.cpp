#include "zoom_manager.h"
#include <algorithm>

ZoomManager::ZoomManager(float initial_zoom) : zoom_level_(initial_zoom), initial_zoom_(initial_zoom) {
    clampZoom();
}

void ZoomManager::zoomIn(float step) {
    zoom_level_ += step;
    clampZoom();
}

void ZoomManager::zoomOut(float step) {
    zoom_level_ -= step;
    clampZoom();
}

void ZoomManager::resetZoom() {
    zoom_level_ = initial_zoom_;
}

void ZoomManager::setZoom(float zoom) {
    zoom_level_ = zoom;
    clampZoom();
}

void ZoomManager::clampZoom() {
    zoom_level_ = std::max(MIN_ZOOM, std::min(MAX_ZOOM, zoom_level_));
}
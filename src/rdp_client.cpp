#include "rdp_client.h"
#include <freerdp/freerdp.h>
#include <freerdp/channels/channels.h>
#include <freerdp/gdi/gdi.h>
#include <freerdp/client/cmdline.h>
#include <freerdp/client/file.h>
#include <freerdp/event.h>
#include <iostream>
#include <cstring>
#include <map>

static std::map<freerdp*, RDPClient*> client_map;
static std::mutex client_map_mutex;


RDPClient::RDPClient() : rdp_instance_(nullptr), rdp_context_(nullptr), connected_(false),
                         cached_width_(0), cached_height_(0), cached_stride_(0) {
    rdp_instance_ = freerdp_new();
    if (!rdp_instance_) {
        throw std::runtime_error("Failed to create FreeRDP instance");
    }

    rdp_instance_->ContextSize = sizeof(rdpContext);
    freerdp_context_new(rdp_instance_);
    rdp_context_ = rdp_instance_->context;

    rdp_instance_->PreConnect = pre_connect_callback;
    rdp_instance_->PostConnect = post_connect_callback;
    rdp_instance_->PostDisconnect = post_disconnect_callback;

    rdpSettings* settings = rdp_context_->settings;
    freerdp_settings_set_uint32(settings, FreeRDP_ColorDepth, 32);
    freerdp_settings_set_bool(settings, FreeRDP_SoftwareGdi, TRUE);
    freerdp_settings_set_bool(settings, FreeRDP_RemoteFxCodec, TRUE);

    // Disable certificate verification for easier local network connections
    freerdp_settings_set_bool(settings, FreeRDP_IgnoreCertificate, TRUE);
    freerdp_settings_set_bool(settings, FreeRDP_AutoAcceptCertificate, TRUE);

    std::lock_guard<std::mutex> lock(client_map_mutex);
    client_map[rdp_instance_] = this;
}

RDPClient::~RDPClient() {
    disconnect();
    if (rdp_instance_) {
        std::lock_guard<std::mutex> lock(client_map_mutex);
        client_map.erase(rdp_instance_);
        freerdp_context_free(rdp_instance_);
        freerdp_free(rdp_instance_);
    }
}

bool RDPClient::connect(const ConnectionConfig& config) {
    if (connected_) {
        return true;
    }

    rdpSettings* settings = rdp_context_->settings;

    freerdp_settings_set_string(settings, FreeRDP_ServerHostname, config.hostname.c_str());
    freerdp_settings_set_uint32(settings, FreeRDP_ServerPort, config.port);
    freerdp_settings_set_string(settings, FreeRDP_Username, config.username.c_str());
    freerdp_settings_set_string(settings, FreeRDP_Password, config.password.c_str());
    if (!config.domain.empty()) {
        freerdp_settings_set_string(settings, FreeRDP_Domain, config.domain.c_str());
    }

    freerdp_settings_set_uint32(settings, FreeRDP_DesktopWidth, config.width);
    freerdp_settings_set_uint32(settings, FreeRDP_DesktopHeight, config.height);

    if (!freerdp_connect(rdp_instance_)) {
        std::cerr << "Failed to connect to RDP server" << std::endl;
        return false;
    }

    connected_ = true;
    return true;
}

void RDPClient::disconnect() {
    if (connected_ && rdp_instance_) {
        freerdp_disconnect(rdp_instance_);
        connected_ = false;
    }
}

void RDPClient::sendKeyEvent(uint16_t keycode, bool pressed) {
    if (!connected_) return;

    freerdp_input_send_keyboard_event_ex(rdp_context_->input, pressed, FALSE, keycode);
}

void RDPClient::sendMouseEvent(int x, int y, uint16_t flags) {
    if (!connected_) return;

    freerdp_input_send_mouse_event(rdp_context_->input, flags, x, y);
}

void RDPClient::processEvents() {
    if (!connected_) return;

    HANDLE events[64];
    DWORD count = freerdp_get_event_handles(rdp_context_, events, 64);

    if (count == 0) return;

    DWORD status = WaitForMultipleObjects(count, events, FALSE, 0);
    if (status == WAIT_FAILED) {
        connected_ = false;
        return;
    }

    if (!freerdp_check_event_handles(rdp_context_)) {
        connected_ = false;
        return;
    }

    // After processing RDP events, trigger frame update if we have a callback
    // FreeRDP's GDI will have updated the primary_buffer during event processing
    onFrameUpdate();
}

BOOL RDPClient::pre_connect_callback(freerdp* instance) {
    // No context access needed here, just return TRUE
    return TRUE;
}

BOOL RDPClient::post_connect_callback(freerdp* instance) {
    rdpSettings* settings = instance->context->settings;

    std::cerr << "PostConnect - Desktop size: " << freerdp_settings_get_uint32(settings, FreeRDP_DesktopWidth)
              << "x" << freerdp_settings_get_uint32(settings, FreeRDP_DesktopHeight) << std::endl;

    // Initialize GDI with BGRA32 format (matches most Windows RDP servers)
    // gdi_init() sets up all internal rendering handlers automatically
    if (!gdi_init(instance, PIXEL_FORMAT_BGRA32)) {
        std::cerr << "Failed to initialize GDI with BGRA32" << std::endl;
        return FALSE;
    }

    rdpGdi* gdi = instance->context->gdi;

    std::cerr << "GDI initialized - Format: " << gdi->dstFormat
              << ", Width: " << gdi->width
              << ", Height: " << gdi->height
              << ", Stride: " << gdi->stride << std::endl;

    // Check if primary buffer was allocated
    if (!gdi->primary_buffer) {
        std::cerr << "ERROR: GDI primary_buffer is NULL after init!" << std::endl;
        return FALSE;
    }

    std::cerr << "GDI primary_buffer allocated: " << (void*)gdi->primary_buffer << std::endl;
    std::cerr << "GDI initialized successfully - buffer will be updated by FreeRDP" << std::endl;

    // Request full screen update
    std::cerr << "Requesting initial screen refresh..." << std::endl;
    gdi_send_suppress_output(gdi, FALSE);

    // Request a refresh of the entire screen
    UINT16 desktop_width = freerdp_settings_get_uint32(settings, FreeRDP_DesktopWidth);
    UINT16 desktop_height = freerdp_settings_get_uint32(settings, FreeRDP_DesktopHeight);

    // Send refresh rect to force Windows to send the desktop
    RECTANGLE_16 refresh_rect;
    refresh_rect.left = 0;
    refresh_rect.top = 0;
    refresh_rect.right = desktop_width;
    refresh_rect.bottom = desktop_height;

    instance->context->update->RefreshRect(instance->context, 1, &refresh_rect);

    return TRUE;
}

void RDPClient::post_disconnect_callback(freerdp* instance) {
    gdi_free(instance);
}


void RDPClient::onFrameUpdate() {
    if (!connected_ || !frame_callback_) return;

    rdpGdi* gdi = rdp_context_->gdi;
    if (!gdi || !gdi->primary_buffer) {
        return;
    }

    // Update cached framebuffer - reallocate if dimensions changed
    if (!cached_framebuffer_ ||
        cached_width_ != gdi->width ||
        cached_height_ != gdi->height ||
        cached_stride_ != gdi->stride) {

        cached_width_ = gdi->width;
        cached_height_ = gdi->height;
        cached_stride_ = gdi->stride;
        cached_framebuffer_ = std::make_unique<uint8_t[]>(cached_stride_ * cached_height_);
    }

    // Copy current framebuffer to cache
    memcpy(cached_framebuffer_.get(), gdi->primary_buffer, cached_stride_ * cached_height_);

    // Call the callback with the cached copy
    // Protect callback execution with loop logic or recursive mutex if needed, 
    // but here we just ensure the object is alive via standard flow. 
    // The frame callback itself is usually safe to be called concurrently if the callee handles it.
    // However, we should ensure the callback member isn't being modified.
    {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (frame_callback_) {
            frame_callback_(cached_framebuffer_.get(), cached_width_, cached_height_, cached_stride_);
        }
    }
}
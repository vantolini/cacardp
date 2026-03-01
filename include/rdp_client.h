#pragma once

#include <freerdp/freerdp.h>
#include <freerdp/gdi/gdi.h>
#include <freerdp/client/rdpei.h>
#include <freerdp/client/rdpgfx.h>
#include <freerdp/update.h>
#include <string>
#include <functional>
#include <mutex>
#include <memory>


class RDPClient {
public:
    struct ConnectionConfig {
        std::string hostname;
        int port = 3389;
        std::string username;
        std::string password;
        std::string domain;
        int width = 1024;
        int height = 768;
    };

    using FrameCallback = std::function<void(const uint8_t* framebuffer, int width, int height, int stride)>;

    RDPClient();
    ~RDPClient();

    bool connect(const ConnectionConfig& config);
    void disconnect();
    bool isConnected() const { return connected_; }

    void setFrameCallback(FrameCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        frame_callback_ = callback;
    }

    void sendKeyEvent(uint16_t keycode, bool pressed);
    void sendMouseEvent(int x, int y, uint16_t flags);

    void processEvents();

private:
    freerdp* rdp_instance_;
    rdpContext* rdp_context_;
    bool connected_;
    FrameCallback frame_callback_;

    // Cached framebuffer copy for smooth rendering
    // Cached framebuffer copy for smooth rendering
    std::unique_ptr<uint8_t[]> cached_framebuffer_;
    int cached_width_;
    int cached_height_;
    int cached_stride_;
    mutable std::mutex callback_mutex_;


    static BOOL pre_connect_callback(freerdp* instance);
    static BOOL post_connect_callback(freerdp* instance);
    static void post_disconnect_callback(freerdp* instance);

    void onFrameUpdate();
};
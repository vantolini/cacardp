#include <iostream>
#include <string>
#include <thread>
#include <chrono>
#include <getopt.h>
#include <signal.h>
#include <execinfo.h>
#include <cstdlib>
#include <atomic>


#include "rdp_client.h"
#include "ascii_renderer.h"
#include "zoom_manager.h"
#include "ocr_text_extractor.h"

volatile std::atomic<bool> running(true);


void printBacktrace() {
    void *array[10];
    size_t size = backtrace(array, 10);
    char **strings = backtrace_symbols(array, size);

    std::cerr << "\n=== SEGFAULT DEBUG BACKTRACE ===" << std::endl;
    for (size_t i = 0; i < size; i++) {
        std::cerr << "[" << i << "] " << strings[i] << std::endl;
    }
    std::cerr << "================================" << std::endl;

    free(strings);
}

void signalHandler(int signum) {
    if (signum == SIGSEGV) {
        std::cerr << "\n=== SEGMENTATION FAULT DETECTED ===" << std::endl;
        printBacktrace();
        std::cerr << "Exiting due to segfault..." << std::endl;
        
        std::system("reset");
        exit(1);
    }
    running = false;
}

void printUsage(const char* program_name) {
    std::cout << "Usage: " << program_name << " [OPTIONS]\n"
              << "Options:\n"
              << "  -h, --host <hostname>    RDP server hostname (required)\n"
              << "  -p, --port <port>        RDP server port (default: 3389)\n"
              << "  -u, --user <username>    Username for authentication\n"
              << "  -P, --password <password> Password for authentication\n"
              << "  -d, --domain <domain>    Domain for authentication\n"
              << "  -w, --width <width>      Desktop width (default: 1024)\n"
              << "  -H, --height <height>    Desktop height (default: 768)\n"
              << "  --debug-frames           Save frames as PPM files for debugging\n"
              << "  --verbose                Enable verbose frame logging\n"
              << "  --monochrome             Disable colors (for ConHost compatibility)\n"
              << "  --ocr                    Enable OCR text overlay (requires Tesseract)\n"
              << "  --no-background          Skip rendering desktop background\n"
              << "  --no-password            Skip password prompt (for passwordless RDP)\n"
              << "  --help                   Show this help message\n\n"
              << "Controls:\n"
              << "  +/-: Zoom in/out\n"
              << "  0: Reset zoom\n"
              << "  q: Quit\n"
              << "  Arrow keys: Navigate (when zoomed)\n";
}

int main(int argc, char* argv[]) {
    RDPClient::ConnectionConfig config;
    bool host_specified = false;
    bool debug_frames = false;
    bool verbose_logging = false;
    bool monochrome_mode = false;
    bool ocr_enabled = false;
    bool skip_background = false;
    bool no_password = false;

    static struct option long_options[] = {
        {"host", required_argument, 0, 'h'},
        {"port", required_argument, 0, 'p'},
        {"user", required_argument, 0, 'u'},
        {"password", required_argument, 0, 'P'},
        {"domain", required_argument, 0, 'd'},
        {"width", required_argument, 0, 'w'},
        {"height", required_argument, 0, 'H'},
        {"debug-frames", no_argument, 0, 1000},
        {"verbose", no_argument, 0, 1001},
        {"monochrome", no_argument, 0, 1002},
        {"ocr", no_argument, 0, 1003},
        {"no-background", no_argument, 0, 1004},
        {"no-password", no_argument, 0, 1005},
        {"help", no_argument, 0, 0},
        {0, 0, 0, 0}
    };

    int option_index = 0;
    int c;

    while ((c = getopt_long(argc, argv, "h:p:u:P:d:w:H:", long_options, &option_index)) != -1) {
        switch (c) {
            case 'h':
                config.hostname = optarg;
                host_specified = true;
                break;
            case 'p':
                config.port = std::stoi(optarg);
                break;
            case 'u':
                config.username = optarg;
                break;
            case 'P':
                config.password = optarg;
                break;
            case 'd':
                config.domain = optarg;
                break;
            case 'w':
                config.width = std::stoi(optarg);
                break;
            case 'H':
                config.height = std::stoi(optarg);
                break;
            case 0:
                if (strcmp(long_options[option_index].name, "help") == 0) {
                    printUsage(argv[0]);
                    return 0;
                }
                break;
            case 1000:
                debug_frames = true;
                break;
            case 1001:
                verbose_logging = true;
                break;
            case 1002:
                monochrome_mode = true;
                break;
            case 1003:
                ocr_enabled = true;
                break;
            case 1004:
                skip_background = true;
                break;
            case 1005:
                no_password = true;
                break;
            case '?':
                printUsage(argv[0]);
                return 1;
        }
    }

    if (!host_specified) {
        std::cerr << "Error: hostname is required\n";
        printUsage(argv[0]);
        return 1;
    }

    if (config.username.empty()) {
        std::cout << "Username: ";
        std::getline(std::cin, config.username);
    }

    if (config.password.empty() && !no_password) {
        std::cout << "Password: ";
        std::system("stty -echo");
        std::getline(std::cin, config.password);
        std::system("stty echo");
        std::cout << std::endl;
    }

    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
    signal(SIGSEGV, signalHandler);

    try {
        if (ocr_enabled) {
            OCRTextExtractor ocr_test;
            if (!ocr_test.isAvailable()) {
                std::cerr << "\nERROR: OCR not available - Tesseract was not found during compilation\n" << std::endl;
                std::cerr << "To enable OCR support:" << std::endl;
                std::cerr << "  1. Install Tesseract: sudo apt install tesseract-ocr libtesseract-dev libleptonica-dev" << std::endl;
                std::cerr << "  2. Reconfigure: cd build && cmake .." << std::endl;
                std::cerr << "  3. Rebuild: make\n" << std::endl;
                return 1;
            }
        }

        FILE* log_file = freopen("cacardp.log", "a", stderr);
        if (log_file) {
            std::cerr << "=== CACARDP Session ===" << std::endl;
        }

        RDPClient rdp_client;
        ASCIIRenderer renderer;
        ZoomManager zoom_manager;

        if (!renderer.initialize(0, 0)) {
            std::cerr << "Failed to initialize ASCII renderer" << std::endl;
            return 1;
        }

        if (debug_frames) {
            renderer.enableFrameDebugging(true);
        }
        if (verbose_logging) {
            renderer.enableVerboseLogging(true);
            std::cerr << "Verbose logging enabled" << std::endl;
        }
        if (ocr_enabled) {
            renderer.enableOCR(true);
        }
        if (skip_background) {
            renderer.setSkipBackground(true);
            std::cout << "Background rendering disabled" << std::endl;
        }

        std::cout << "Connecting to " + config.hostname + "..." << std::endl;

        auto last_render_time = std::chrono::steady_clock::now();
        const int target_fps = 15;
        const auto frame_interval = std::chrono::milliseconds(1000 / target_fps);

        rdp_client.setFrameCallback([&](const uint8_t* framebuffer, int width, int height, int stride) {
            if (!running || !rdp_client.isConnected()) {
                return;
            }

            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_render_time);

            if (elapsed < frame_interval) {
                return;
            }

            last_render_time = now;
            renderer.setZoom(zoom_manager.getZoom());
            renderer.renderBitmap(framebuffer, width, height, stride);
        });

        if (!rdp_client.connect(config)) {
            std::cerr << "Failed to connect to RDP server" << std::endl;
            return 1;
        }

        std::cout << "Connected! Use +/- to zoom, 0 to reset, q to quit, click to send mouse events" << std::endl;

        int fb_width = config.width;
        int fb_height = config.height;

        int last_mouse_x = 0;
        int last_mouse_y = 0;

        while (running && rdp_client.isConnected()) {
            rdp_client.processEvents();

            caca_event_t ev;
            if (renderer.getFullEvent(&ev, 10)) { 
                int ev_type = caca_get_event_type(&ev);

                if (ev_type & CACA_EVENT_MOUSE_MOTION) {
                    last_mouse_x = caca_get_event_mouse_x(&ev);
                    last_mouse_y = caca_get_event_mouse_y(&ev);
                }

                if (ev_type & (CACA_EVENT_MOUSE_PRESS | CACA_EVENT_MOUSE_RELEASE)) {
                    int canvas_x = caca_get_event_mouse_x(&ev);
                    int canvas_y = caca_get_event_mouse_y(&ev);

                    if (canvas_x < 0 || canvas_x > 10000 || canvas_y < 0 || canvas_y > 10000) {
                        canvas_x = last_mouse_x;
                        canvas_y = last_mouse_y;
                        std::cerr << "Using last known mouse position: (" << canvas_x << "," << canvas_y << ")" << std::endl;
                    } else {
                        last_mouse_x = canvas_x;
                        last_mouse_y = canvas_y;
                    }

                    int button = caca_get_event_mouse_button(&ev);

                    if (ev_type & CACA_EVENT_MOUSE_PRESS) {
                        if (button == 4) {
                            zoom_manager.zoomIn();
                            std::cerr << "Mouse wheel zoom in: " << (int)(zoom_manager.getZoom() * 100) << "%" << std::endl;
                            continue;
                        } else if (button == 5) {
                            zoom_manager.zoomOut();
                            std::cerr << "Mouse wheel zoom out: " << (int)(zoom_manager.getZoom() * 100) << "%" << std::endl;
                            continue;
                        }
                    } else if (ev_type & CACA_EVENT_MOUSE_RELEASE) {
                        if (button == 4 || button == 5) {
                            continue;
                        }
                    }

                    int fb_x, fb_y;
                    renderer.canvasToFramebuffer(canvas_x, canvas_y, fb_x, fb_y, fb_width, fb_height);

                    uint16_t flags = 0;
                    if (button == 1) flags = 0x1000;  // PTR_FLAGS_BUTTON1 (left)
                    else if (button == 2) flags = 0x2000;  // PTR_FLAGS_BUTTON2 (right)
                    else if (button == 3) flags = 0x4000;  // PTR_FLAGS_BUTTON3 (middle)
                    else {
                        std::cerr << "Unknown mouse button: " << button << " - ignoring" << std::endl;
                        continue;
                    }

                    if (ev_type & CACA_EVENT_MOUSE_PRESS) {
                        flags |= 0x8000;  // PTR_FLAGS_DOWN
                    }

                    rdp_client.sendMouseEvent(fb_x, fb_y, flags);
                    std::cerr << "Mouse " << (ev_type & CACA_EVENT_MOUSE_PRESS ? "press" : "release")
                             << " button=" << button << " canvas(" << canvas_x << "," << canvas_y << ")"
                             << " -> fb(" << fb_x << "," << fb_y << ")" << std::endl;
                }
                else if (ev_type & CACA_EVENT_KEY_PRESS) {
                    int ch = caca_get_event_key_ch(&ev);
                    switch (ch) {
                    case 'q':
                    case 'Q':
                    case 27: // ESC
                        running = false;
                        break;
                    case '+':
                    case '=':
                        zoom_manager.zoomIn();
                        std::cerr << "Zoom: " << (int)(zoom_manager.getZoom() * 100) << "%" << std::endl;
                        break;
                    case '-':
                    case '_':
                        zoom_manager.zoomOut();
                        std::cerr << "Zoom: " << (int)(zoom_manager.getZoom() * 100) << "%" << std::endl;
                        break;
                    case '0':
                        zoom_manager.resetZoom();
                        renderer.resetPan();
                        std::cerr << "Reset zoom and pan" << std::endl;
                        break;
                    case CACA_KEY_UP:
                        if (zoom_manager.getZoom() > 1.1f) {
                            renderer.adjustPanOffset(0, -10);
                        } else {
                            rdp_client.sendKeyEvent(0x26, true);
                            rdp_client.sendKeyEvent(0x26, false);
                        }
                        break;
                    case CACA_KEY_DOWN:
                        if (zoom_manager.getZoom() > 1.1f) {
                            renderer.adjustPanOffset(0, 10);
                        } else {
                            rdp_client.sendKeyEvent(0x28, true);
                            rdp_client.sendKeyEvent(0x28, false);
                        }
                        break;
                    case CACA_KEY_LEFT:
                        if (zoom_manager.getZoom() > 1.1f) {
                            renderer.adjustPanOffset(-10, 0);
                        } else {
                            rdp_client.sendKeyEvent(0x25, true);
                            rdp_client.sendKeyEvent(0x25, false);
                        }
                        break;
                    case CACA_KEY_RIGHT:
                        if (zoom_manager.getZoom() > 1.1f) {
                            renderer.adjustPanOffset(10, 0);
                        } else {
                            rdp_client.sendKeyEvent(0x27, true);
                            rdp_client.sendKeyEvent(0x27, false);
                        }
                        break;
                    case CACA_KEY_F1:
                    case CACA_KEY_F2:
                    case CACA_KEY_F3:
                    case CACA_KEY_F4:
                    case CACA_KEY_F5:
                    case CACA_KEY_F6:
                    case CACA_KEY_F7:
                    case CACA_KEY_F8:
                    case CACA_KEY_F9:
                    case CACA_KEY_F10:
                    case CACA_KEY_F11:
                    case CACA_KEY_F12:
                        rdp_client.sendKeyEvent(0x70 + (ch - CACA_KEY_F1), true);
                        rdp_client.sendKeyEvent(0x70 + (ch - CACA_KEY_F1), false);
                        break;
                    case 'w':
                    case 'W':
                        if (ch == 'w') {  // lowercase w = Windows key
                            rdp_client.sendKeyEvent(0x5B, true);
                            rdp_client.sendKeyEvent(0x5B, false);
                            std::cerr << "Sent Windows key" << std::endl;
                            break;
                        }
                        [[fallthrough]];
                    default:
                        if (ch >= 32 && ch <= 126) {
                            rdp_client.sendKeyEvent(ch, true);
                            rdp_client.sendKeyEvent(ch, false);
                        }
                        break;
                    }
                }
            }

            std::this_thread::sleep_for(std::chrono::milliseconds(16)); // ~60 FPS
        }

        rdp_client.setFrameCallback(nullptr);
        rdp_client.disconnect();

    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << std::endl;
        std::system("reset");
        return 1;
    }

    std::system("reset");
    return 0;
}
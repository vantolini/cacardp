# cacardp - ASCII RDP client for text-only Linux consoles

This is a Windows RDP client that runs on Linux consoles, rendering a remote Windows desktop as ASCII art using [libcaca](http://caca.zoy.org/wiki/libcaca).

This was vibe-coded a few months ago. It shouldn't exist, it serves no purpose in the real world and I have contributed to melting the poles.


![](cacardp.webp)

## Why

Back in 2004, when i was working at [datafull.com](https://en.wikipedia.org/wiki/Cuatro_Cabezas#Internet), a good friend of mine showed me the movie Pulp Fiction being rendered in beautifully colored characters on a terminal, thanks to [libcaca](http://caca.zoy.org/wiki/libcaca). No need for an X server.

If you stood back a few meters and squinted, it was like seeing the actual movie.

This got stuck in the back of my mind for the past 20 years, and did nothing about it until recently.

If you are under a threatening situation, and only have a terminal, and you MUST access a Windows desktop, this still wouldn't be a good choice, but a better one than none.

## Features

- Connect to Windows RDP servers from Linux console
- Real-time rendering of remote desktop as ASCII art
- **OCR Text Extraction**: Extract and overlay text from the remote desktop (requires Tesseract)
- Zoom in/out functionality for better readability
- **Monochrome Mode**: Compatible with terminals that don't support full color (e.g., standard Windows ConHost)
- **Passwordless Support**: Connect to RDP servers without a password
- Keyboard and mouse input forwarding
- Works entirely in terminal without GUI

## Dependencies

- FreeRDP 3.x (libfreerdp3-dev, libfreerdp-client3-dev)
- libcaca (libcaca-dev)
- WinPR 3.x (libwinpr3-dev)
- CMake

### Optional (for OCR support)
- Tesseract 4.x/5.x (libtesseract-dev)
- Leptonica (libleptonica-dev)

## Installation

### Ubuntu/Debian:
```bash
sudo apt update
sudo apt install cmake libfreerdp3-dev libfreerdp-client3-dev libcaca-dev libwinpr3-dev

# Optional: For OCR support
sudo apt install tesseract-ocr libtesseract-dev libleptonica-dev
```

## Building

```bash
mkdir build
cd build
cmake ..
make
```

## Usage

```bash
./cacardp -h <hostname> -u <username> [-p <port>] [-P <password>] [options]
```

### Options:
- `-h, --host <hostname>`: RDP server hostname (required)
- `-p, --port <port>`: RDP server port (default: 3389)
- `-u, --user <username>`: Username for authentication
- `-P, --password <password>`: Password for authentication
- `-d, --domain <domain>`: Domain for authentication
- `-w, --width <width>`: Desktop width (default: 1024)
- `-H, --height <height>`: Desktop height (default: 768)
- `--ocr`: Enable OCR text overlay (requires Tesseract)
- `--monochrome`: Disable colors (for ConHost compatibility)
- `--no-background`: Skip rendering desktop background
- `--no-password`: Skip password prompt (for passwordless RDP)
- `--debug-frames`: Save frames as PPM files for debugging
- `--verbose`: Enable verbose frame logging
- `--help`: Show help message

### Controls:
- `+/-`: Zoom in/out
- `0`: Reset zoom to 1x
- `q`: Quit application
- `Arrow keys`: Navigate (also forwarded to remote desktop when not zoomed/panning)
- `Other keys`: Forwarded to remote desktop

### Example:
```bash
./cacardp -h 192.168.1.100 -u Administrator --ocr --no-background
```

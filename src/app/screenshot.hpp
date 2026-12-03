#pragma once
#include <functional>
#include <string>

namespace fn {

// Desktop debugging aid for screenshot tests: FNTVNX_SCREENSHOT=<png> FNTVNX_SCREENSHOT_DELAY=<s>.
// After the delay the next rendered frame is read back with glReadPixels, written as PNG and the app
// exits. No-op on Switch. Call once after the window exists.
void screenshotInstallFromEnv();

// Captures the frame drawn a few frames from now (desktop only) and calls done(ok) on the UI thread.
void screenshotRequest(const std::string& path, std::function<void(bool)> done);

// FNTVNX_KEYS="down,down,a,wait:800,shot:/tmp/x.png,quit" scripts gamepad input for focus-navigation tests.
// Keys: up down left right a b x y l r zl zr plus minus; wait:<ms>; shot:<png>; quit.
// FNTVNX_KEYS_DELAY (ms, default 2500) is the wait before the script starts.
void scriptInstallFromEnv();

// Writes an RGBA8 image (top-down rows) as PNG; returns false on I/O error. Exposed for tests.
bool writePng(const std::string& path, const unsigned char* rgba, int width, int height);

}  // namespace fn

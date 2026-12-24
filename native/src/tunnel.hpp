#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Tunnel {
    void StartBackend();
    void ShutdownBackend();
    bool IsServerReady();
    std::string BuildUploadHtmlPage(const std::vector<uint8_t>& png_bytes);
    void SearchLens(std::vector<uint8_t> png_bytes, std::function<void()> on_error = {});
}

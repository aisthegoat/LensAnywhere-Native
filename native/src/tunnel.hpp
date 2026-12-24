#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Tunnel {
    void StartBackend();
    void ShutdownBackend();
    bool IsServerReady();
    bool UploadImageToGoogleLens(const std::vector<uint8_t>& png_bytes, std::wstring& out_result_url);
    void SearchLens(std::vector<uint8_t> png_bytes, std::function<void()> on_error = {});
}

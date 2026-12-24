#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#include "tunnel.hpp"
#include "settings.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr size_t kMaxUploadBytes = 50u * 1024u * 1024u;
constexpr size_t kMaxResponseBytes = 256u * 1024u;
constexpr DWORD kWriteChunkSize = 65536u;

struct WinHttpHandle {
    HINTERNET h = nullptr;
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
    ~WinHttpHandle() {
        if (h) WinHttpCloseHandle(h);
    }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    explicit operator bool() const { return h != nullptr; }
    HINTERNET get() const { return h; }
};

std::string GenerateBoundary() {
    std::random_device rd;
    uint64_t r1 = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
    uint64_t r2 = static_cast<uint64_t>(GetTickCount64()) ^ (static_cast<uint64_t>(rd()) << 16);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "----LensAnywhereBoundary%016llx%016llx",
                  static_cast<unsigned long long>(r1),
                  static_cast<unsigned long long>(r2));
    return std::string(buf);
}

bool WriteAllChunks(HINTERNET hReq, const void* data, size_t len) {
    const uint8_t* ptr = static_cast<const uint8_t*>(data);
    size_t offset = 0;
    while (offset < len) {
        DWORD to_write = static_cast<DWORD>(std::min<size_t>(kWriteChunkSize, len - offset));
        DWORD written = 0;
        if (!WinHttpWriteData(hReq, ptr + offset, to_write, &written) || written != to_write) {
            return false;
        }
        offset += written;
    }
    return true;
}

bool QueryLocationHeader(HINTERNET hReq, std::wstring& out_location) {
    DWORD size = 0;
    WinHttpQueryHeaders(
        hReq,
        WINHTTP_QUERY_LOCATION,
        WINHTTP_HEADER_NAME_BY_INDEX,
        WINHTTP_NO_OUTPUT_BUFFER,
        &size,
        WINHTTP_NO_HEADER_INDEX
    );
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) {
        return false;
    }

    std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
    DWORD buf_bytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    if (!WinHttpQueryHeaders(
            hReq,
            WINHTTP_QUERY_LOCATION,
            WINHTTP_HEADER_NAME_BY_INDEX,
            buf.data(),
            &buf_bytes,
            WINHTTP_NO_HEADER_INDEX)) {
        return false;
    }

    buf.resize(buf_bytes / sizeof(wchar_t));
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    if (buf.empty()) return false;

    if (buf.front() == L'/') {
        out_location = L"https://lens.google.com" + buf;
    } else {
        out_location = std::move(buf);
    }
    return out_location.rfind(L"https://", 0) == 0;
}

void ReplaceAll(std::string& s, const std::string& from, const std::string& to) {
    if (from.empty()) return;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
}

bool ExtractSearchUrlFromBody(HINTERNET hReq, std::wstring& out_url) {
    std::string body;
    body.reserve(16384);
    DWORD avail = 0;
    while (body.size() < kMaxResponseBytes && WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
        size_t remaining = kMaxResponseBytes - body.size();
        size_t to_read = std::min<size_t>(avail, remaining);
        size_t cur = body.size();
        body.resize(cur + to_read);
        DWORD got = 0;
        if (!WinHttpReadData(hReq, body.data() + cur, static_cast<DWORD>(to_read), &got) || got == 0) {
            body.resize(cur);
            break;
        }
        body.resize(cur + got);
    }

    const std::string needle = "https://www.google.com/search?";
    size_t start = body.find(needle);
    if (start == std::string::npos) return false;

    size_t end = start;
    while (end < body.size()) {
        unsigned char c = static_cast<unsigned char>(body[end]);
        if (c == '"' || c == '\'' || c == '<' || c == '>' ||
            c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            break;
        }
        ++end;
    }

    std::string url = body.substr(start, end - start);
    ReplaceAll(url, "&amp;", "&");
    out_url = Utf8ToWide(url);
    return out_url.rfind(L"https://", 0) == 0;
}

}  // namespace

namespace Tunnel {

void StartBackend() {}

void ShutdownBackend() {}

bool IsServerReady() {
    return true;
}

bool UploadImageToGoogleLens(const std::vector<uint8_t>& png_bytes, std::wstring& out_result_url) {
    out_result_url.clear();
    if (png_bytes.empty() || png_bytes.size() > kMaxUploadBytes) {
        return false;
    }

    std::string boundary = GenerateBoundary();
    std::string header_part =
        "--" + boundary + "\r\n"
        "Content-Disposition: form-data; name=\"encoded_image\"; filename=\"image.png\"\r\n"
        "Content-Type: image/png\r\n\r\n";
    std::string footer_part = "\r\n--" + boundary + "--\r\n";
    size_t total_len = header_part.size() + png_bytes.size() + footer_part.size();
    if (total_len > 0xFFFFFFFFu) {
        return false;
    }

    int vpw = GetSystemMetrics(SM_CXSCREEN);
    int vph = GetSystemMetrics(SM_CYSCREEN);
    if (vpw <= 0) vpw = 1920;
    if (vph <= 0) vph = 1080;

    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();

    wchar_t path[160];
    std::swprintf(path, 160, L"/v3/upload?re=df&stcs=%lld&vpw=%d&vph=%d&ep=subb",
                  static_cast<long long>(ms), vpw, vph);

    WinHttpHandle hSession(WinHttpOpen(
        L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    ));
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession.get(), 10000, 10000, 15000, 20000);

    WinHttpHandle hConn(WinHttpConnect(hSession.get(), L"lens.google.com", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!hConn) return false;

    const wchar_t* accept_types[] = {
        L"text/html",
        L"application/xhtml+xml",
        L"application/xml;q=0.9",
        L"*/*;q=0.8",
        nullptr
    };

    WinHttpHandle hReq(WinHttpOpenRequest(
        hConn.get(),
        L"POST",
        path,
        nullptr,
        L"https://lens.google.com/",
        accept_types,
        WINHTTP_FLAG_SECURE
    ));
    if (!hReq) return false;

    DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(hReq.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

    std::wstring req_headers =
        L"Content-Type: multipart/form-data; boundary=" + Utf8ToWide(boundary) + L"\r\n"
        L"Origin: https://lens.google.com\r\n";

    BOOL sent = WinHttpSendRequest(
        hReq.get(),
        req_headers.c_str(),
        static_cast<DWORD>(req_headers.size()),
        WINHTTP_NO_REQUEST_DATA,
        0,
        static_cast<DWORD>(total_len),
        0
    );
    if (!sent) return false;

    if (!WriteAllChunks(hReq.get(), header_part.data(), header_part.size()) ||
        !WriteAllChunks(hReq.get(), png_bytes.data(), png_bytes.size()) ||
        !WriteAllChunks(hReq.get(), footer_part.data(), footer_part.size())) {
        return false;
    }

    if (!WinHttpReceiveResponse(hReq.get(), nullptr)) {
        return false;
    }

    DWORD status_code = 0;
    DWORD status_size = sizeof(status_code);
    if (!WinHttpQueryHeaders(
            hReq.get(),
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &status_code,
            &status_size,
            WINHTTP_NO_HEADER_INDEX)) {
        return false;
    }

    if (status_code >= 300 && status_code < 400) {
        return QueryLocationHeader(hReq.get(), out_result_url);
    }
    if (status_code == 200) {
        return ExtractSearchUrlFromBody(hReq.get(), out_result_url);
    }
    return false;
}

void SearchLens(std::vector<uint8_t> png_bytes, std::function<void()> on_error) {
    std::thread([bytes = std::move(png_bytes), err_cb = std::move(on_error)]() {
        std::wstring result_url;
        if (UploadImageToGoogleLens(bytes, result_url)) {
            ShellExecuteW(nullptr, L"open", result_url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else if (err_cb) {
            err_cb();
        }
    }).detach();
}

}  // namespace Tunnel

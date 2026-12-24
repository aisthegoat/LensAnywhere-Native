#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>

#include "tunnel.hpp"
#include "settings.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr size_t kMaxUploadBytes = 50u * 1024u * 1024u;
constexpr int kSendChunkSize = 65536;
constexpr int kMaxRequestBytes = 8192;

std::atomic<bool> g_wsa_ready{false};

std::string GenerateTokenHex32() {
    std::random_device rd;
    uint64_t r1 = (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
    uint64_t r2 = static_cast<uint64_t>(GetTickCount64()) ^ (static_cast<uint64_t>(rd()) << 16);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%016llx%016llx",
                  static_cast<unsigned long long>(r1),
                  static_cast<unsigned long long>(r2));
    return std::string(buf);
}

std::string Base64Encode(const std::vector<uint8_t>& data) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);

    size_t i = 0;
    while (i + 2 < data.size()) {
        uint32_t n = (static_cast<uint32_t>(data[i]) << 16) |
                     (static_cast<uint32_t>(data[i + 1]) << 8) |
                     static_cast<uint32_t>(data[i + 2]);
        out.push_back(kAlphabet[(n >> 18) & 0x3Fu]);
        out.push_back(kAlphabet[(n >> 12) & 0x3Fu]);
        out.push_back(kAlphabet[(n >> 6) & 0x3Fu]);
        out.push_back(kAlphabet[n & 0x3Fu]);
        i += 3;
    }

    if (i < data.size()) {
        uint32_t n = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < data.size()) {
            n |= static_cast<uint32_t>(data[i + 1]) << 8;
        }
        out.push_back(kAlphabet[(n >> 18) & 0x3Fu]);
        out.push_back(kAlphabet[(n >> 12) & 0x3Fu]);
        if (i + 1 < data.size()) {
            out.push_back(kAlphabet[(n >> 6) & 0x3Fu]);
        } else {
            out.push_back('=');
        }
        out.push_back('=');
    }

    return out;
}

bool SendAll(SOCKET s, const char* data, size_t len) {
    size_t offset = 0;
    while (offset < len) {
        int chunk = static_cast<int>(std::min<size_t>(static_cast<size_t>(kSendChunkSize), len - offset));
        int sent = send(s, data + offset, chunk, 0);
        if (sent <= 0) return false;
        offset += static_cast<size_t>(sent);
    }
    return true;
}

std::string ParseRequestPath(const std::string& req) {
    size_t sp1 = req.find(' ');
    if (sp1 == std::string::npos) return {};
    size_t sp2 = req.find(' ', sp1 + 1);
    if (sp2 == std::string::npos || sp2 <= sp1 + 1) return {};
    return req.substr(sp1 + 1, sp2 - sp1 - 1);
}

void DrainAndClose(SOCKET client) {
    shutdown(client, SD_SEND);
    DWORD drain_timeout = 200;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&drain_timeout), sizeof(drain_timeout));
    char buf[512];
    auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(200)) {
        int r = recv(client, buf, sizeof(buf), 0);
        if (r <= 0) break;
    }
    closesocket(client);
}

}  // namespace

namespace Tunnel {

void StartBackend() {
    if (g_wsa_ready.load()) return;
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) {
        g_wsa_ready.store(true);
    }
}

void ShutdownBackend() {
    if (g_wsa_ready.exchange(false)) {
        WSACleanup();
    }
}

bool IsServerReady() {
    return true;
}

std::string BuildUploadHtmlPage(const std::vector<uint8_t>& png_bytes) {
    std::string b64 = Base64Encode(png_bytes);

    std::string html;
    html.reserve(b64.size() + 1400);
    html +=
        "<!doctype html>\n"
        "<html lang=\"en\">\n"
        "<head>\n"
        "<meta charset=\"utf-8\">\n"
        "<meta name=\"referrer\" content=\"no-referrer\">\n"
        "<title>Opening Google Lens...</title>\n"
        "<style>"
        "body{margin:0;min-height:100vh;display:flex;align-items:center;justify-content:center;"
        "background:#121214;color:#e4e4e7;font-family:'Segoe UI',sans-serif;}"
        ".box{text-align:center;padding:24px;}"
        "button{margin-top:12px;padding:10px 18px;border:0;border-radius:8px;background:#2563eb;"
        "color:#fff;font-size:14px;font-weight:600;cursor:pointer;}"
        "button:hover{background:#1d4ed8;}"
        "</style>\n"
        "</head>\n"
        "<body>\n"
        "<div class=\"box\">\n"
        "<div>Opening Google Lens...</div>\n"
        "<form id=\"f\" method=\"POST\" enctype=\"multipart/form-data\">\n"
        "  <input id=\"inp\" type=\"file\" name=\"encoded_image\" hidden>\n"
        "  <button type=\"submit\">Continue to Google Lens</button>\n"
        "</form>\n"
        "</div>\n"
        "<script>\n"
        "(function(){\n"
        "  var b64=\"";
    html += b64;
    html +=
        "\";\n"
        "  var bin=atob(b64);\n"
        "  var u8=new Uint8Array(bin.length);\n"
        "  for(var i=0;i<bin.length;i++){u8[i]=bin.charCodeAt(i);}\n"
        "  var file=new File([u8],\"image.png\",{type:\"image/png\"});\n"
        "  var dt=new DataTransfer();\n"
        "  dt.items.add(file);\n"
        "  document.getElementById(\"inp\").files=dt.files;\n"
        "  var w=window.innerWidth||1920;\n"
        "  var h=window.innerHeight||1080;\n"
        "  var form=document.getElementById(\"f\");\n"
        "  form.action=\"https://lens.google.com/v3/upload?re=df&stcs=\"+Date.now()+\"&vpw=\"+w+\"&vph=\"+h+\"&ep=subb\";\n"
        "  form.submit();\n"
        "})();\n"
        "</script>\n"
        "</body>\n"
        "</html>\n";
    return html;
}

void SearchLens(std::vector<uint8_t> png_bytes, std::function<void()> on_error) {
    if (png_bytes.empty() || png_bytes.size() > kMaxUploadBytes) {
        if (on_error) on_error();
        return;
    }

    std::thread([bytes = std::move(png_bytes), err_cb = std::move(on_error)]() mutable {
        bool local_wsa = false;
        if (!g_wsa_ready.load()) {
            WSADATA wsa{};
            if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
                if (err_cb) err_cb();
                return;
            }
            local_wsa = true;
        }
        auto cleanup_wsa = [&]() {
            if (local_wsa) WSACleanup();
        };

        std::string html = BuildUploadHtmlPage(bytes);
        bytes.clear();
        bytes.shrink_to_fit();

        std::string expected_path = "/s/" + GenerateTokenHex32();

        SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (ls == INVALID_SOCKET) {
            cleanup_wsa();
            if (err_cb) err_cb();
            return;
        }

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;

        if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR ||
            listen(ls, 4) == SOCKET_ERROR) {
            closesocket(ls);
            cleanup_wsa();
            if (err_cb) err_cb();
            return;
        }

        int addr_len = sizeof(addr);
        if (getsockname(ls, reinterpret_cast<sockaddr*>(&addr), &addr_len) == SOCKET_ERROR) {
            closesocket(ls);
            cleanup_wsa();
            if (err_cb) err_cb();
            return;
        }
        uint16_t port = ntohs(addr.sin_port);

        std::string url_utf8 = "http://127.0.0.1:" + std::to_string(port) + expected_path;
        std::wstring url_wide = Utf8ToWide(url_utf8);
        HINSTANCE sh_res = ShellExecuteW(nullptr, L"open", url_wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(sh_res) <= 32) {
            closesocket(ls);
            cleanup_wsa();
            if (err_cb) err_cb();
            return;
        }

        bool served = false;
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);

        while (std::chrono::steady_clock::now() < deadline) {
            fd_set readfds;
            FD_ZERO(&readfds);
            FD_SET(ls, &readfds);
            timeval tv{};
            tv.tv_sec = 0;
            tv.tv_usec = 250000;

            int sel = select(0, &readfds, nullptr, nullptr, &tv);
            if (sel <= 0) continue;

            SOCKET client = accept(ls, nullptr, nullptr);
            if (client == INVALID_SOCKET) continue;

            DWORD io_timeout = 3000;
            setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&io_timeout), sizeof(io_timeout));
            setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&io_timeout), sizeof(io_timeout));

            std::string req;
            req.reserve(1024);
            char buf[1024];
            while (req.size() < static_cast<size_t>(kMaxRequestBytes)) {
                int n = recv(client, buf, sizeof(buf), 0);
                if (n <= 0) break;
                req.append(buf, buf + n);
                if (req.find("\r\n\r\n") != std::string::npos) break;
            }

            std::string path = ParseRequestPath(req);
            if (path == expected_path) {
                char hdr[256];
                int hlen = std::snprintf(
                    hdr, sizeof(hdr),
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Type: text/html; charset=utf-8\r\n"
                    "Content-Length: %zu\r\n"
                    "Cache-Control: no-store, max-age=0\r\n"
                    "Connection: close\r\n\r\n",
                    html.size()
                );
                if (hlen > 0 && SendAll(client, hdr, static_cast<size_t>(hlen))) {
                    SendAll(client, html.data(), html.size());
                }
                if (!served) {
                    served = true;
                    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                }
            } else if (path == "/favicon.ico") {
                const char resp[] = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
                SendAll(client, resp, sizeof(resp) - 1);
            } else {
                const char resp[] =
                    "HTTP/1.1 404 Not Found\r\n"
                    "Content-Length: 9\r\n"
                    "Connection: close\r\n\r\n"
                    "Not Found";
                SendAll(client, resp, sizeof(resp) - 1);
            }

            DrainAndClose(client);
        }

        closesocket(ls);
        cleanup_wsa();
    }).detach();
}

}  // namespace Tunnel

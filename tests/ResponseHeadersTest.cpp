#include "httpclient/HttpClient.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace http_client;

namespace {

struct LocalNoProxySettings : HttpClientSettings {
    void applyCurlEasySettings(CURL* handle) const override {
        HttpClientSettings::applyCurlEasySettings(handle);
        curl_easy_setopt(handle, CURLOPT_PROXY, "");
    }
};

class LoopbackServer {
public:
    using Handler = std::function<std::string(const std::string&)>;

    explicit LoopbackServer(std::vector<Handler> handlers)
        : handlers_(std::move(handlers)) {
        listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listenFd_ < 0)
            throw std::runtime_error("socket() failed");

        int reuse = 1;
        ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;

        if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
            ::close(listenFd_);
            throw std::runtime_error("bind() failed");
        }
        if (::listen(listenFd_, 4) < 0) {
            ::close(listenFd_);
            throw std::runtime_error("listen() failed");
        }

        socklen_t len = sizeof(addr);
        if (::getsockname(listenFd_, reinterpret_cast<sockaddr*>(&addr), &len) < 0) {
            ::close(listenFd_);
            throw std::runtime_error("getsockname() failed");
        }
        port_ = ntohs(addr.sin_port);

        thread_ = std::thread([this] { serve(); });
    }

    ~LoopbackServer() {
        if (thread_.joinable())
            thread_.join();
        if (listenFd_ >= 0)
            ::close(listenFd_);
    }

    uint16_t port() const { return port_; }

private:
    void serve() {
        for (const auto& handler : handlers_) {
            int clientFd = ::accept(listenFd_, nullptr, nullptr);
            if (clientFd < 0)
                return;

            std::string rawRequest;
            char buf[1024];
            size_t headerEnd = std::string::npos;
            size_t expectedBodyLen = 0;

            while (true) {
                ssize_t n = ::recv(clientFd, buf, sizeof(buf), 0);
                if (n <= 0)
                    break;
                rawRequest.append(buf, static_cast<size_t>(n));
                if (headerEnd == std::string::npos) {
                    headerEnd = rawRequest.find("\r\n\r\n");
                    if (headerEnd != std::string::npos) {
                        const std::string headers = rawRequest.substr(0, headerEnd);
                        const std::string key = "Content-Length:";
                        auto pos = headers.find(key);
                        if (pos != std::string::npos) {
                            expectedBodyLen = static_cast<size_t>(
                                std::stoul(headers.substr(pos + key.size())));
                        }
                    }
                }
                if (headerEnd != std::string::npos &&
                    rawRequest.size() >= headerEnd + 4 + expectedBodyLen) {
                    break;
                }
            }

            const std::string rawResponse = handler(rawRequest);
            size_t sent = 0;
            while (sent < rawResponse.size()) {
                ssize_t n = ::send(clientFd, rawResponse.data() + sent,
                                   rawResponse.size() - sent, 0);
                if (n <= 0)
                    break;
                sent += static_cast<size_t>(n);
            }
            ::shutdown(clientFd, SHUT_WR);
            ::close(clientFd);
        }
    }

    int listenFd_ = -1;
    uint16_t port_ = 0;
    std::vector<Handler> handlers_;
    std::thread thread_;
};

} // namespace

int main() {
    try {
        LoopbackServer server({
            [](const std::string& req) -> std::string {
                if (req.rfind("GET /headers HTTP/", 0) != 0)
                    return "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n";
                return "HTTP/1.1 200 OK\r\n"
                       "Content-Type: text/plain\r\n"
                       "Content-Length: 11\r\n"
                       "X-Custom-CRLF: alpha\r\n"
                       "X-Custom-LF: beta\n"
                       "\r\n"
                       "hello world";
            },
            [](const std::string& req) -> std::string {
                if (req.rfind("POST /stream HTTP/", 0) != 0 ||
                    req.find("\r\n\r\nping") == std::string::npos)
                    return "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n";
                return "HTTP/1.1 201 Created\r\n"
                       "X-Stream-Mode: close-delimited\r\n"
                       "Connection: close\r\n"
                       "\r\n"
                       "pong-payload";
            }
        });

        LocalNoProxySettings settings;
        const std::string baseUrl = "http://127.0.0.1:" + std::to_string(server.port());

        // 1. Blocking transfer with Content-Length and CRLF/LF headers
        {
            HttpRequest req;
            req.url = baseUrl + "/headers";
            req.methodName = "GET";

            HttpTransfer transfer(req, RequestPolicy{}, settings);
            transfer.perform_blocking();
            const auto& resp = transfer.getResponse();

            if (resp.status != 200)
                throw std::runtime_error("unexpected status for /headers: " + std::to_string(resp.status));
            if (resp.body != "hello world")
                throw std::runtime_error("unexpected body for /headers: " + resp.body);

            const std::vector<std::string> expectedHeaders = {
                "Content-Type: text/plain",
                "Content-Length: 11",
                "X-Custom-CRLF: alpha",
                "X-Custom-LF: beta"
            };
            if (resp.headers != expectedHeaders)
                throw std::runtime_error("parsed response headers mismatch for /headers");
        }

        // 2. Pooled async client without Content-Length
        {
            HttpClient client(settings);
            HttpRequest req;
            req.url = baseUrl + "/stream";
            req.methodName = "POST";
            req.body = "ping";

            const HttpResponse resp = client.request(req);
            if (resp.status != 201)
                throw std::runtime_error("unexpected status for /stream: " + std::to_string(resp.status));
            if (resp.body != "pong-payload")
                throw std::runtime_error("unexpected body for /stream: " + resp.body);

            const std::vector<std::string> expectedHeaders = {
                "X-Stream-Mode: close-delimited",
                "Connection: close"
            };
            if (resp.headers != expectedHeaders)
                throw std::runtime_error("parsed response headers mismatch for /stream");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}

#ifndef TCP_CLIENT_HEADER
#define TCP_CLIENT_HEADER

#include <sys/types.h>

#include <chrono>
#include <span>
#include <string>
#include <string_view>

#include "SocketClass.h"

namespace scribble {

class IClientSocket {
public:
    IClientSocket() = default;
    virtual ~IClientSocket() = default;

    IClientSocket(const IClientSocket&) = delete;
    IClientSocket& operator=(const IClientSocket&) = delete;
    IClientSocket(IClientSocket&&) = delete;
    IClientSocket& operator=(IClientSocket&&) = delete;

    [[nodiscard]] virtual ssize_t recv(std::span<char> buffer) = 0;
    virtual bool send(std::span<const char> data) = 0;
    virtual int closeSocket() = 0;
    virtual bool setSocketNonBlocking(bool enabled) = 0;
    virtual bool setSocketTimeout(std::chrono::milliseconds timeout) = 0;
    [[nodiscard]] virtual int getFd() const noexcept = 0;
    [[nodiscard]] virtual std::string getFdString() const = 0;
    [[nodiscard]] virtual bool isConnected() const noexcept = 0;
};

class TCPClient final : public SocketClass, public IClientSocket {
public:
    explicit TCPClient(ILogger& logger);
    TCPClient(int desc, ILogger& logger);
    ~TCPClient() override = default;

    TCPClient(const TCPClient&) = delete;
    TCPClient& operator=(const TCPClient&) = delete;
    TCPClient(TCPClient&&) = delete;
    TCPClient& operator=(TCPClient&&) = delete;

    bool connect(std::string_view ip, std::string_view port);

    [[nodiscard]] ssize_t recv(std::span<char> buffer) override;
    bool send(std::span<const char> data) override;
    int closeSocket() override;
    bool setSocketNonBlocking(bool enabled) override;
    bool setSocketTimeout(std::chrono::milliseconds timeout) override;
    [[nodiscard]] int getFd() const noexcept override;
    [[nodiscard]] std::string getFdString() const override;
    [[nodiscard]] bool isConnected() const noexcept override;

private:
    bool connected_ = false;
};

}  // namespace scribble

#endif

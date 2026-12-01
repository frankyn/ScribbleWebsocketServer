#ifndef TCP_LISTENER_HEADER
#define TCP_LISTENER_HEADER

#include <chrono>
#include <cstdint>
#include <memory>

#include "SocketClass.h"
#include "TCPClient.h"

namespace scribble {

class ITcpListener {
public:
    ITcpListener() = default;
    virtual ~ITcpListener() = default;

    ITcpListener(const ITcpListener&) = delete;
    ITcpListener& operator=(const ITcpListener&) = delete;
    ITcpListener(ITcpListener&&) = delete;
    ITcpListener& operator=(ITcpListener&&) = delete;

    virtual bool bind(std::uint16_t port) = 0;
    virtual bool listen(int queue) = 0;
    [[nodiscard]] virtual std::unique_ptr<IClientSocket> accept(
        std::chrono::milliseconds timeout) = 0;
    [[nodiscard]] virtual std::uint16_t boundPort() const noexcept = 0;
    virtual void wake() = 0;
    virtual void closeListener() = 0;
};

class TCPListener final : public SocketClass, public ITcpListener {
public:
    explicit TCPListener(ILogger& logger);
    ~TCPListener() override;

    TCPListener(const TCPListener&) = delete;
    TCPListener& operator=(const TCPListener&) = delete;
    TCPListener(TCPListener&&) = delete;
    TCPListener& operator=(TCPListener&&) = delete;

    bool bind(std::uint16_t port) override;
    bool listen(int queue) override;
    [[nodiscard]] std::unique_ptr<IClientSocket> accept(
        std::chrono::milliseconds timeout) override;
    [[nodiscard]] std::uint16_t boundPort() const noexcept override;
    void wake() override;
    void closeListener() override;

private:
    void resetPort();

    int wakeFd_ = -1;
    std::uint16_t portNumber_ = 0;
    bool isBinded_ = false;
    bool isListening_ = false;
};

}  // namespace scribble

#endif

#ifndef CONNECTION_HEADER
#define CONNECTION_HEADER

#include <sys/types.h>

#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "./common/TCPClient.h"
#include "./protocols/WSProtocol.h"

namespace scribble {

class Connection {
public:
    Connection(std::unique_ptr<IClientSocket> socket,
               std::unique_ptr<WSProtocol> protocol);
    ~Connection() = default;

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) = delete;
    Connection& operator=(Connection&&) = delete;

    [[nodiscard]] int getSocket() const noexcept;
    [[nodiscard]] std::string getSocket_str() const;
    [[nodiscard]] const std::string& getID() const noexcept;

    [[nodiscard]] ssize_t recv(std::span<char> outBuffer);
    bool send(std::span<const char> data);
    bool setNonBlocking(bool enabled);
    int close();

    [[nodiscard]] int handshake(std::string_view input,
                                WSAttributes* attributes) const;
    [[nodiscard]] std::string decode(std::string_view input) const;
    [[nodiscard]] std::string encode(std::string_view input,
                                     WSOpcode opcode = WSOpcode::Text) const;
    [[nodiscard]] std::size_t packetLength(std::string_view input) const;
    [[nodiscard]] bool packetComplete(std::string_view input) const;
    [[nodiscard]] WSOpcode packetOpcode(std::string_view input) const;

    std::size_t appendBuffer(std::string_view input);
    std::size_t setBuffer(std::string input);
    [[nodiscard]] const std::string& getBuffer() const noexcept;

    [[nodiscard]] static std::string gen_random(std::size_t len = 10);

private:
    std::string uniqueID_;
    std::string buffer_;

    std::unique_ptr<IClientSocket> socket_;
    std::unique_ptr<WSProtocol> protocol_;
};

}  // namespace scribble

#endif

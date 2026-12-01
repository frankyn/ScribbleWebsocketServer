#include "Connection.h"

#include <mutex>
#include <random>
#include <utility>

namespace scribble {

Connection::Connection(std::unique_ptr<IClientSocket> socket,
                       std::unique_ptr<WSProtocol> protocol)
    : uniqueID_(gen_random(10)),
      socket_(std::move(socket)),
      protocol_(std::move(protocol)) {}

std::string Connection::gen_random(std::size_t len) {
    static constexpr std::string_view kAlphanum =
        "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    static std::mutex rngMutex;
    static std::mt19937 engine(std::random_device{}());

    const std::scoped_lock lock(rngMutex);
    std::uniform_int_distribution<std::size_t> dist(0, kAlphanum.size() - 1);

    std::string id;
    id.reserve(len);
    for (std::size_t i = 0; i < len; ++i) {
        id.push_back(kAlphanum[dist(engine)]);
    }
    return id;
}

int Connection::getSocket() const noexcept {
    return socket_ ? socket_->getFd() : -1;
}

const std::string& Connection::getID() const noexcept { return uniqueID_; }

std::string Connection::getSocket_str() const {
    return socket_ ? socket_->getFdString() : "-1";
}

ssize_t Connection::recv(std::span<char> outBuffer) {
    if (!socket_) {
        return -1;
    }
    return socket_->recv(outBuffer);
}

bool Connection::send(std::span<const char> data) {
    if (!socket_) {
        return false;
    }
    return socket_->send(data);
}

bool Connection::setNonBlocking(bool enabled) {
    return socket_ && socket_->setSocketNonBlocking(enabled);
}

int Connection::close() {
    if (!socket_) {
        return 0;
    }
    return socket_->closeSocket();
}

int Connection::handshake(std::string_view input,
                          WSAttributes* attributes) const {
    if (!protocol_) {
        return -1;
    }
    return protocol_->handshake(input, attributes);
}

std::string Connection::decode(std::string_view input) const {
    if (!protocol_) {
        return {};
    }
    return protocol_->decode(input);
}

std::string Connection::encode(std::string_view input, WSOpcode opcode) const {
    if (!protocol_) {
        return {};
    }
    return protocol_->encode(input, opcode);
}

std::size_t Connection::appendBuffer(std::string_view input) {
    buffer_.append(input);
    return buffer_.size();
}

std::size_t Connection::setBuffer(std::string input) {
    buffer_ = std::move(input);
    return buffer_.size();
}

bool Connection::packetComplete(std::string_view input) const {
    return protocol_ && protocol_->packetComplete(input);
}

std::size_t Connection::packetLength(std::string_view input) const {
    return protocol_ ? protocol_->packetRealLength(input) : 0;
}

WSOpcode Connection::packetOpcode(std::string_view input) const {
    return protocol_ ? protocol_->packetOpcode(input) : WSOpcode::Continuation;
}

const std::string& Connection::getBuffer() const noexcept { return buffer_; }

}  // namespace scribble

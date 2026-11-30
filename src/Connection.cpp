#include "Connection.h"

#include <mutex>
#include <random>
#include <utility>

Connection::Connection(std::unique_ptr<IClientSocket> socket,
                       std::unique_ptr<WSFrameCodec> codec)
    : uniqueID_(gen_random(10)),
      socket_(std::move(socket)),
      codec_(std::move(codec)) {}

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

bool Connection::sendMessage(std::string_view payload, WSOpcode opcode) {
    if (!socket_ || !codec_) {
        return false;
    }
    const std::string encoded = codec_->encode(payload, opcode);
    return socket_->send(encoded);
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

std::optional<IncomingMessage> Connection::nextMessage() {
    if (!codec_ || buffer_.empty()) {
        return std::nullopt;
    }

    const std::size_t msgLength = codec_->packetRealLength(buffer_);
    if (msgLength == 0 || !codec_->packetComplete(buffer_)) {
        return std::nullopt;
    }

    const std::string_view rawFrame(buffer_.data(), msgLength);
    IncomingMessage msg;
    msg.opcode = codec_->packetOpcode(rawFrame);
    msg.payload = codec_->decode(rawFrame);
    buffer_.erase(0, msgLength);
    return msg;
}

std::string Connection::decode(std::string_view input) const {
    if (!codec_) {
        return {};
    }
    return codec_->decode(input);
}

std::string Connection::encode(std::string_view input, WSOpcode opcode) const {
    if (!codec_) {
        return {};
    }
    return codec_->encode(input, opcode);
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
    return codec_ && codec_->packetComplete(input);
}

std::size_t Connection::packetLength(std::string_view input) const {
    return codec_ ? codec_->packetRealLength(input) : 0;
}

WSOpcode Connection::packetOpcode(std::string_view input) const {
    return codec_ ? codec_->packetOpcode(input) : WSOpcode::Continuation;
}

const std::string& Connection::getBuffer() const noexcept { return buffer_; }

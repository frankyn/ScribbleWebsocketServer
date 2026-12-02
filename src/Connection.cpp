#include <random>
#include <utility>
#include "Connection.h"

namespace scribble {

Connection::Connection(int desc, std::unique_ptr<WSProtocol> proto)
        : Connection(desc, std::move(proto), generateID(10)) {
}

Connection::Connection(int desc, std::unique_ptr<WSProtocol> proto, std::string id)
        : uniqueID(std::move(id)), socket(desc), protocol(std::move(proto)) {
}

Connection::~Connection() = default;

std::string Connection::generateID(int len) {
    static const char alphanum[] =
            "0123456789"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
            "abcdefghijklmnopqrstuvwxyz";
    // One engine per thread (selectors create connections concurrently),
    // seeded from the OS so IDs differ between runs.
    thread_local std::mt19937 engine{std::random_device{}()};
    std::uniform_int_distribution<std::size_t> pick(0, sizeof(alphanum) - 2);
    std::string id;
    for (int i = 0; i < len; ++i) {
        id += alphanum[pick(engine)];
    }
    return id;
}

int Connection::getSocket() {
    return socket.getSocket();
}

std::string Connection::getID() {
    return uniqueID;
}

std::string Connection::getSocket_str() {
    return socket.getSocket_str();
}

int Connection::recv(void *data, size_t len) {
    return socket.recv(data, len);
}

int Connection::recvNonBlocking(void *data, size_t len) {
    return socket.recv(data, len, MSG_DONTWAIT);
}

bool Connection::setReceiveTimeout(std::chrono::milliseconds timeout) {
    return socket.setReceiveTimeout(timeout);
}

int Connection::send(const void *data, size_t len) {
    return socket.send(data, len);
}

int Connection::sendMessage(const std::string &message, WSOpcode opcode) {
    std::string encoded = protocol->encode(message, opcode);
    return send(encoded.c_str(), encoded.length());
}

int Connection::close() {
    return socket.close();
}

int Connection::handshake(const std::string &input, WSAttributes *attributes) {
    return protocol->handshake(input, attributes);
}

void Connection::appendIncoming(const std::string &data) {
    buffer.append(data);
}

size_t Connection::bufferedBytes() const {
    return buffer.size();
}

bool Connection::nextMessage(IncomingMessage &message) {
    unsigned long msgLength = protocol->packetRealLength(buffer);
    if (msgLength == 0 || !protocol->packetComplete(buffer)) {
        return false;
    }
    std::string packet = buffer.substr(0, msgLength);
    buffer = buffer.substr(msgLength);
    message.opcode = protocol->packetOpcode(packet);
    message.payload = protocol->decode(packet);
    return true;
}

}  // namespace scribble

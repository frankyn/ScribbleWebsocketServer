#include <cerrno>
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
    // Checked before queueing, so one message of any size can always wait.
    if (sendFailed || pendingBytes() > maxPendingBytes) {
        sendFailed = true;
        return -1;
    }
    std::string encoded = protocol->encode(message, opcode);
    outbox += encoded;
    if (!flush()) {
        return -1;
    }
    return static_cast<int>(encoded.size());
}

bool Connection::flush() {
    while (!sendFailed && outPos < outbox.size()) {
        long sent = socket.sendNonBlocking(outbox.data() + outPos, outbox.size() - outPos);
        if (sent > 0) {
            outPos += static_cast<size_t>(sent);
        } else if (sent < 0 && errno == EINTR) {
            continue;
        } else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            break;  // the channel calls flush() again when epoll says writable
        } else {
            sendFailed = true;
        }
    }
    if (outPos == outbox.size()) {
        outbox.clear();
        outPos = 0;
    } else if (outPos > outbox.size() / 2) {
        outbox.erase(0, outPos);
        outPos = 0;
    }
    return !sendFailed;
}

size_t Connection::pendingBytes() const {
    return outbox.size() - outPos;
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
    return buffer.size() - readPos + messagePayload.size();
}

bool Connection::protocolError() const {
    return failed;
}

void Connection::compact() {
    if (readPos > 0) {
        buffer.erase(0, readPos);
        readPos = 0;
    }
}

bool Connection::nextMessage(IncomingMessage &message) {
    while (!failed) {
        WSFrame frame;
        size_t consumed = 0;
        WSParse result = protocol->parseFrame(std::string_view(buffer).substr(readPos), frame, consumed);
        if (result == WSParse::Incomplete) {
            compact();
            return false;
        }
        if (result == WSParse::Error) {
            break;
        }
        readPos += consumed;
        switch (frame.opcode) {
        case WSOpcode::Close:
        case WSOpcode::Ping:
        case WSOpcode::Pong:
            // Control frames may arrive between fragments (RFC 6455 5.4).
            message.opcode = frame.opcode;
            message.payload = std::move(frame.payload);
            return true;
        case WSOpcode::Continuation:
            if (!inMessage) {
                failed = true;  // nothing to continue
                continue;
            }
            messagePayload += frame.payload;
            break;
        default:
            if (inMessage) {
                failed = true;  // new message before the last one finished
                continue;
            }
            inMessage = true;
            messageOpcode = frame.opcode;
            messagePayload = std::move(frame.payload);
            break;
        }
        if (frame.fin) {
            inMessage = false;
            message.opcode = messageOpcode;
            message.payload = std::move(messagePayload);
            messagePayload.clear();
            return true;
        }
    }
    failed = true;
    buffer.clear();
    readPos = 0;
    messagePayload.clear();
    return false;
}

}  // namespace scribble

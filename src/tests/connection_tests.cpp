// Unit tests for Connection: buffering, message framing and sending.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../Connection.h"
#include "../protocols/rfc_6455/RFC_6455.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void connectionHoldsBackPartialFrame() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming("\x81\x05Hel");  // frame cut short

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered);
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversFrameOnceComplete() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming("\x81\x05Hel");
    connection.appendIncoming("lo");

    bool delivered = connection.nextMessage(message);

    CHECK(delivered);
    CHECK(message.opcode == WSOpcode::Text && message.payload == "Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversEachMessageOnce() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming("\x81\x05Hello");
    connection.nextMessage(message);

    bool deliveredAgain = connection.nextMessage(message);

    CHECK(!deliveredAgain);
    connection.close();
    ::close(fds[1]);
}

void connectionJoinsFragmentsIntoOneMessage() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    // Fragments ending in a final frame decode as one message.
    connection.appendIncoming(std::string("\x01\x02He\x01\x01l\x81\x02lo", 11));

    bool delivered = connection.nextMessage(message);

    CHECK(delivered && message.payload == "Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversTwoMessagesFromOneRead() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage first, second;
    connection.appendIncoming(std::string("\x81\x02hi\x81\x03you", 9));

    bool deliveredFirst = connection.nextMessage(first);
    bool deliveredSecond = connection.nextMessage(second);

    CHECK(deliveredFirst && first.payload == "hi");
    CHECK(deliveredSecond && second.payload == "you");
    connection.close();
    ::close(fds[1]);
}

void connectionDeliversPingAsControlMessage() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(std::string("\x89\x02hi", 4));

    bool delivered = connection.nextMessage(message);

    CHECK(delivered);
    CHECK(message.opcode == WSOpcode::Ping && message.payload == "hi");
    connection.close();
    ::close(fds[1]);
}

void connectionSendMessageEncodes() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());

    connection.sendMessage("Hello");

    CHECK(readAll(fds[1]) == "\x81\x05Hello");
    connection.close();
    ::close(fds[1]);
}

void connectionCloseIsIdempotent() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    auto connection = std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>());
    connection->close();
    int reused = ::dup(fds[1]);  // takes the lowest free descriptor: fds[0]

    connection.reset();  // must not close fds[0] again

    CHECK(::fcntl(reused, F_GETFD) != -1);
    ::close(reused);
    ::close(fds[1]);
}

void sendToClosedPeerReturnsError() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    ::close(fds[1]);

    // Without MSG_NOSIGNAL this raises SIGPIPE and ends the process.
    int sent = connection.sendMessage("anyone there?");

    CHECK(sent == -1);
}

}  // namespace

void runConnectionTests() {
    RUN(connectionHoldsBackPartialFrame);
    RUN(connectionDeliversFrameOnceComplete);
    RUN(connectionDeliversEachMessageOnce);
    RUN(connectionJoinsFragmentsIntoOneMessage);
    RUN(connectionDeliversTwoMessagesFromOneRead);
    RUN(connectionDeliversPingAsControlMessage);
    RUN(connectionSendMessageEncodes);
    RUN(connectionCloseIsIdempotent);
    RUN(sendToClosedPeerReturnsError);
}

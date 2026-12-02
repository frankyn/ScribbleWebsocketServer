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
    connection.appendIncoming(clientFrame("Hello").substr(0, 9));  // frame cut short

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
    std::string frame = clientFrame("Hello");
    connection.appendIncoming(frame.substr(0, 9));
    connection.appendIncoming(frame.substr(9));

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
    connection.appendIncoming(clientFrame("Hello"));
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
    connection.appendIncoming(clientFrame("He", WSOpcode::Text, false) +
                              clientFrame("l", WSOpcode::Continuation, false) +
                              clientFrame("lo", WSOpcode::Continuation));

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
    connection.appendIncoming(clientFrame("hi") + clientFrame("you"));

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
    connection.appendIncoming(clientFrame("hi", WSOpcode::Ping));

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

void connectionReturnsPingBetweenFragments() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage first, second;
    // RFC 6455 section 5.4: control frames may arrive between fragments.
    connection.appendIncoming(clientFrame("Hel", WSOpcode::Text, false) +
                              clientFrame("ping", WSOpcode::Ping) +
                              clientFrame("lo", WSOpcode::Continuation));

    bool deliveredFirst = connection.nextMessage(first);
    bool deliveredSecond = connection.nextMessage(second);

    CHECK(deliveredFirst && first.opcode == WSOpcode::Ping && first.payload == "ping");
    CHECK(deliveredSecond && second.opcode == WSOpcode::Text && second.payload == "Hello");
    CHECK(!connection.protocolError());
    connection.close();
    ::close(fds[1]);
}

void connectionRejectsUnmaskedFrames() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(RFC_6455().encode("Hello"));  // server-style: unmasked

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered);
    CHECK(connection.protocolError());
    connection.close();
    ::close(fds[1]);
}

void connectionRejectsContinuationWithoutMessage() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(clientFrame("lo", WSOpcode::Continuation));

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered && connection.protocolError());
    connection.close();
    ::close(fds[1]);
}

void connectionRejectsNewMessageBeforeLastFinishes() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(clientFrame("He", WSOpcode::Text, false) + clientFrame("new"));

    bool delivered = connection.nextMessage(message);

    CHECK(!delivered && connection.protocolError());
    connection.close();
    ::close(fds[1]);
}

void connectionCountsUnfinishedFragmentsAsBuffered() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    connection.appendIncoming(clientFrame(std::string(1000, 'x'), WSOpcode::Text, false));

    connection.nextMessage(message);

    CHECK(connection.bufferedBytes() >= 1000);
    connection.close();
    ::close(fds[1]);
}

void connectionReadsManySmallFragmentsInLinearTime() {
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    Connection connection(fds[0], std::make_unique<RFC_6455>());
    IncomingMessage message;
    // 200,000 one-byte fragments (1.4 MB). Rescanning the buffer for every
    // frame took minutes; reading each frame once takes milliseconds.
    std::string data = clientFrame("x", WSOpcode::Text, false);
    for (int i = 0; i < 200000; ++i) {
        data += clientFrame("x", WSOpcode::Continuation, false);
    }
    data += clientFrame("x", WSOpcode::Continuation);
    auto started = std::chrono::steady_clock::now();

    connection.appendIncoming(data);
    bool delivered = connection.nextMessage(message);

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(2));
    CHECK(delivered && message.payload.size() == 200002);
    connection.close();
    ::close(fds[1]);
}

}  // namespace

void runConnectionTests() {
    RUN(connectionHoldsBackPartialFrame);
    RUN(connectionDeliversFrameOnceComplete);
    RUN(connectionDeliversEachMessageOnce);
    RUN(connectionJoinsFragmentsIntoOneMessage);
    RUN(connectionDeliversTwoMessagesFromOneRead);
    RUN(connectionDeliversPingAsControlMessage);
    RUN(connectionReturnsPingBetweenFragments);
    RUN(connectionRejectsUnmaskedFrames);
    RUN(connectionRejectsContinuationWithoutMessage);
    RUN(connectionRejectsNewMessageBeforeLastFinishes);
    RUN(connectionCountsUnfinishedFragmentsAsBuffered);
    RUN(connectionReadsManySmallFragmentsInLinearTime);
    RUN(connectionSendMessageEncodes);
    RUN(connectionCloseIsIdempotent);
    RUN(sendToClosedPeerReturnsError);
}

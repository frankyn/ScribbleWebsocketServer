// Unit tests for Channel: reading, dispatching and sending on its connections.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../Channel.h"
#include "../ChannelRegistry.h"
#include "../Connection.h"
#include "../protocols/rfc_6455/RFC_6455.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void channelClosesConnectionsOverTheLimit() {
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::make_unique<RecordingScript>(), 1);
    channel.start();
    int first[2], second[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, first) == 0);
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, second) == 0);
    channel.addConnection(std::make_unique<Connection>(first[0], std::make_unique<RFC_6455>()));
    CHECK(channel.isFull());

    channel.addConnection(std::make_unique<Connection>(second[0], std::make_unique<RFC_6455>()));

    CHECK(channel.usersConnected() == 1);
    // Close frame with status 1013 (Try Again Later).
    CHECK(readBytes(second[1], 4).substr(0, 4) == std::string("\x88\x11\x03\xf5", 4));
    ::close(first[1]);
    ::close(second[1]);
    channel.stop();
}

void channelReadsWholeBurstFromOneEvent() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));
    // Three 5000-byte messages in one write: well over one 4 KB read, and
    // edge-triggered epoll reports the data only once.
    std::string burst;
    for (char c : std::string("abc")) {
        burst += clientFrame(std::string(5000, c));
    }

    ssize_t sent = ::send(fds[1], burst.c_str(), burst.size(), 0);
    waitUntil([&] { return script->messages().size() >= 3; });

    CHECK(sent == (ssize_t) burst.size());
    std::vector<std::string> received = script->messages();
    CHECK(received.size() == 3);
    CHECK(received[0] == std::string(5000, 'a'));
    CHECK(received[2] == std::string(5000, 'c'));
    ::close(fds[1]);
    channel.stop();
}

void channelAnswersControlFrames() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();

    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));
    RFC_6455 codec;

    // Ping is answered with a Pong carrying the same payload.
    std::string ping = clientFrame("are you there", WSOpcode::Ping);
    CHECK(::send(fds[1], ping.c_str(), ping.size(), 0) == (ssize_t) ping.size());
    std::string pong = codec.encode("are you there", WSOpcode::Pong);
    CHECK(readBytes(fds[1], pong.size()) == pong);

    // A Pong is ignored; text still reaches the script.
    std::string frames = clientFrame("unsolicited", WSOpcode::Pong) + clientFrame("hello");
    CHECK(::send(fds[1], frames.c_str(), frames.size(), 0) == (ssize_t) frames.size());
    CHECK(waitFor([&] { return script->messages().size() == 1; }));

    // Close is echoed with its status code, then the connection is removed.
    std::string close = clientFrame(std::string("\x03\xe8", 2) + "bye", WSOpcode::Close);
    CHECK(::send(fds[1], close.c_str(), close.size(), 0) == (ssize_t) close.size());
    CHECK(readBytes(fds[1], 4) == std::string("\x88\x02\x03\xe8", 4));
    CHECK(waitFor([&] { return channel.usersConnected() == 0; }));
    CHECK(script->count("onDisconnect") == 1);
    char byte;
    CHECK(::recv(fds[1], &byte, 1, 0) == 0);  // server hung up

    // Control payloads never reached the script.
    std::vector<std::string> received = script->messages();
    CHECK(received.size() == 1 && received[0] == "hello");
    ::close(fds[1]);
    channel.stop();
}

void channelDisconnectsOversizedMessage() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();

    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));

    // A masked frame header announcing 32 MB, then data until the server
    // gives up.
    std::string header("\x81\xff\x00\x00\x00\x00\x02\x00\x00\x00\x01\x02\x03\x04", 14);
    CHECK(::send(fds[1], header.c_str(), header.size(), MSG_NOSIGNAL) == (ssize_t) header.size());
    std::string chunk(size_t{64} * 1024, 'x');
    size_t sent = 0;
    while (sent < size_t{20} * 1024 * 1024) {
        ssize_t n = ::send(fds[1], chunk.c_str(), chunk.size(), MSG_NOSIGNAL);
        if (n <= 0) {
            break;  // server closed the connection
        }
        sent += static_cast<size_t>(n);
    }
    CHECK(waitFor([&] { return channel.usersConnected() == 0; }));
    CHECK(script->messages().empty());
    ::close(fds[1]);
    channel.stop();
}

void channelDropsClientsThatStopReading() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int slow[2], fast[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, slow) == 0);
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fast) == 0);
    channel.addConnection(std::make_unique<Connection>(slow[0], std::make_unique<RFC_6455>()));
    channel.addConnection(std::make_unique<Connection>(fast[0], std::make_unique<RFC_6455>()));
    std::string slowID = script->connected()[0];
    auto started = std::chrono::steady_clock::now();

    // 20 MB to a client that never reads: each send used to block, holding
    // the channel lock, once the socket buffer was full.
    for (int i = 0; i < 20; ++i) {
        channel.sendTo(slowID, std::string(size_t{1024} * 1024, 'x'));
    }

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(2));
    CHECK(waitFor([&] { return channel.usersConnected() == 1; }));
    // The other client is still served.
    std::string hello = clientFrame("hello");
    CHECK(::send(fast[1], hello.c_str(), hello.size(), 0) == (ssize_t) hello.size());
    CHECK(waitFor([&] { return script->messages().size() == 1; }));
    ::close(slow[1]);
    ::close(fast[1]);
    channel.stop();
}

void channelSendsQueuedDataWhenClientCatchesUp() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));
    std::string id = script->connected()[0];
    // Larger than a socket buffer, so most of it waits in the queue.
    std::string big(size_t{4} * 1024 * 1024, 'y');
    std::string expected = RFC_6455().encode(big);

    channel.sendTo(id, big);
    std::string received;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (received.size() < expected.size() && std::chrono::steady_clock::now() < deadline) {
        received += readBytes(fds[1], expected.size() - received.size());
    }

    CHECK(received == expected);
    CHECK(channel.usersConnected() == 1);
    ::close(fds[1]);
    channel.stop();
}

void channelRemovesConnectionWhenClientHangsUp() {
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::make_unique<RecordingScript>());
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));

    ::close(fds[1]);
    waitUntil([&] { return channel.usersConnected() == 0; });

    CHECK(channel.usersConnected() == 0);
    channel.stop();
}

void channelRefusesDuplicateConnectionID() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int first[2], second[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, first) == 0);
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, second) == 0);
    channel.addConnection(std::make_unique<Connection>(first[0], std::make_unique<RFC_6455>(), "same"));

    channel.addConnection(std::make_unique<Connection>(second[0], std::make_unique<RFC_6455>(), "same"));

    CHECK(channel.usersConnected() == 1);
    CHECK(script->count("onConnect") == 1);
    char byte;
    CHECK(::recv(second[1], &byte, 1, 0) == 0);  // duplicate was hung up on
    // The first connection still works.
    std::string hello = clientFrame("hello");
    CHECK(::send(first[1], hello.c_str(), hello.size(), 0) == (ssize_t) hello.size());
    CHECK(waitFor([&] { return script->messages().size() == 1; }));
    ::close(first[1]);
    ::close(second[1]);
    channel.stop();
}

void channelClosesConnectionOnProtocolError() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));

    std::string unmasked = RFC_6455().encode("hello");
    CHECK(::send(fds[1], unmasked.c_str(), unmasked.size(), 0) == (ssize_t) unmasked.size());

    // Close frame with status 1002 (protocol error), then removal.
    CHECK(readBytes(fds[1], 4) == std::string("\x88\x02\x03\xea", 4));
    CHECK(waitFor([&] { return channel.usersConnected() == 0; }));
    CHECK(script->messages().empty());
    ::close(fds[1]);
    channel.stop();
}

void channelAnswersPingBetweenFragments() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "-- script"};
    Channel channel(record, std::move(owned));
    channel.start();
    int fds[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    channel.addConnection(std::make_unique<Connection>(fds[0], std::make_unique<RFC_6455>()));

    std::string frames = clientFrame("Hel", WSOpcode::Text, false) +
                         clientFrame("ping", WSOpcode::Ping) +
                         clientFrame("lo", WSOpcode::Continuation);
    CHECK(::send(fds[1], frames.c_str(), frames.size(), 0) == (ssize_t) frames.size());

    std::string pong = RFC_6455().encode("ping", WSOpcode::Pong);
    CHECK(readBytes(fds[1], pong.size()) == pong);
    CHECK(waitFor([&] { return script->messages().size() == 1; }));
    CHECK(script->messages()[0] == "Hello");
    ::close(fds[1]);
    channel.stop();
}

void channelDoesNotStartWhenScriptFailsToLoad() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    script->failLoads = true;
    ChannelRecord record = {1, "Chat", "chat", "broken"};
    Channel channel(record, std::move(owned));

    bool started = channel.start();

    CHECK(!started);
    CHECK(!channel.IsRunning());
    CHECK(script->count("init") == 0);
}

void channelKeepsOldScriptWhenReloadFails() {
    auto owned = std::make_unique<RecordingScript>();
    RecordingScript *script = owned.get();  // owned by the channel
    ChannelRecord record = {1, "Chat", "chat", "good"};
    Channel channel(record, std::move(owned));
    channel.start();
    channel.updateScript("broken");
    script->failLoads = true;

    channel.doBeat();

    // currentScript() reports the broken script, so the synchronizer does
    // not queue it again; the old handlers keep running.
    CHECK(channel.currentScript() == "broken");
    CHECK(script->count("onBeat") == 1);
    channel.stop();
}

void channelReloadsScriptOnBeat() {
    ChannelRecord record = {1, "Chat", "chat", "v1"};
    Channel channel(record, std::make_unique<RecordingScript>());
    channel.start();
    channel.updateScript("v2");

    channel.doBeat();

    CHECK(channel.currentScript() == "v2");
    channel.stop();
}

}  // namespace

void runChannelTests() {
    RUN(channelDoesNotStartWhenScriptFailsToLoad);
    RUN(channelKeepsOldScriptWhenReloadFails);
    RUN(channelReloadsScriptOnBeat);
    RUN(channelClosesConnectionsOverTheLimit);
    RUN(channelReadsWholeBurstFromOneEvent);
    RUN(channelAnswersControlFrames);
    RUN(channelDisconnectsOversizedMessage);
    RUN(channelClosesConnectionOnProtocolError);
    RUN(channelAnswersPingBetweenFragments);
    RUN(channelDropsClientsThatStopReading);
    RUN(channelSendsQueuedDataWhenClientCatchesUp);
    RUN(channelRemovesConnectionWhenClientHangsUp);
    RUN(channelRefusesDuplicateConnectionID);
}

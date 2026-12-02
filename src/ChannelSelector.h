#include <chrono>
#include <memory>
#include "./common/ThreadClass.h"
#include "./protocols/WSProtocol.h"
#include "ChannelInterfaces.h"
#include "ConnectionQueue.h"

#ifndef CHANNEL_SELECTOR_HEADER
#define CHANNEL_SELECTOR_HEADER

namespace scribble {

/*
	ChannelSelector:
		Takes accepted sockets from the queue, performs the protocol handshake
		and hands the connection to the channel named in the request.

		The protocol and the channel lookup are injected, so new protocol
		versions or routing rules do not require changes here.
*/

class ChannelSelector : public ThreadClass {
public:
    // A client that has not sent a complete opening request within
    // `timeout` of being handled is disconnected, so idle or slow sockets
    // cannot tie up the selector threads.
    ChannelSelector(ConnectionQueue &connectionQueue, WSProtocolFactory &protocolFactory,
                    ChannelDirectory &directory,
                    std::chrono::milliseconds timeout = std::chrono::seconds(10));

    ~ChannelSelector() override;

    // Handshake one accepted socket and route it. Public for testing.
    void handle(int desc);

private:
    void Setup() override;
    void Execute() override;

    // Reads the opening handshake and hands the connection to its channel.
    // Returns false, leaving the connection with the caller, if the
    // handshake fails or no channel takes it.
    bool routeAfterHandshake(std::unique_ptr<Connection> &connection);

    ConnectionQueue &queue;
    WSProtocolFactory &protocols;
    ChannelDirectory &channels;
    std::chrono::milliseconds handshakeTimeout;
};

}  // namespace scribble

#endif

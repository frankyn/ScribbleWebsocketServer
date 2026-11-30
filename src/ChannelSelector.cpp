#include "ChannelSelector.h"
#include "Connection.h"

// How long a selector waits for a socket before re-checking for shutdown.
static const int QUEUE_POLL_MS = 500;

ChannelSelector::ChannelSelector(ConnectionQueue &queue,
                                 WSProtocolFactory &protocols,
                                 ChannelDirectory &channels)
        : queue(queue), protocols(protocols), channels(channels) {
}

ChannelSelector::~ChannelSelector() {
    RequestStop();
    Wait();
}

void ChannelSelector::Setup() {
    Log("Channel Selector: started");
}

void ChannelSelector::Execute(void *arg) {
    while (!StopRequested()) {
        int desc = 0;
        if (queue.pop(desc, QUEUE_POLL_MS)) {
            handle(desc);
        }
    }
}

void ChannelSelector::handle(int desc) {
    Log("Channel Selector: new connection");
    Connection *connection = new Connection(desc, protocols.create());

    Log("Channel Selector: waiting for handshake");
    char buffer[1024];
    int bytes = connection->recv(buffer, sizeof(buffer));

    Log("Channel Selector: handshake checking");
    if (bytes > 0) {
        Log("Channel Selector: handshake received");
        WSAttributes attributes;
        if (connection->handshake(std::string(buffer, bytes), &attributes) == 0) {
            connection->send(attributes.response.c_str(), attributes.response.length());
            if (channels.route(attributes.channel, connection)) {
                Log("Channel Selector: Connection sent to: " + attributes.channel);
                return;
            }
            Log("Channel Selector: Channel Not found");
        } else {
            Log("Channel Selector: unable to find protocol");
        }
    }

    connection->close();
    delete connection;  // Protocol is freed within ~Connection()
}

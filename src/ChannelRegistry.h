#ifndef CHANNEL_REGISTRY_HEADER
#define CHANNEL_REGISTRY_HEADER

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "ChannelInterfaces.h"

namespace scribble {

/*
    ChannelRegistry:
        Owns the running channels, keyed by channel key. Thread-safe: the
        listener thread adds channels while selector threads route new
        connections into them.
*/
class ChannelRegistry : public ChannelDirectory {
public:
    ChannelRegistry();
    ChannelRegistry(const ChannelRegistry &) = delete;
    ChannelRegistry &operator=(const ChannelRegistry &) = delete;

    // Stops every channel; the map then destroys them.
    ~ChannelRegistry() override;

    // Takes ownership. Returns false (and destroys `channel`) if the key is
    // already registered.
    bool add(const std::string &key, std::unique_ptr<ManagedChannel> channel);

    // Returns nullptr if there is no channel with this key. The registry
    // keeps ownership; channels are not removed while it lives, so the
    // pointer stays valid.
    ManagedChannel *find(const std::string &key);

    // ChannelDirectory
    bool exists(const std::string &channel) override;
    bool hasRoom(const std::string &channel) override;
    bool route(const std::string &channel, std::unique_ptr<Connection> &connection) override;

    void beatAll();
    void stopAll();
    int usersConnected();

    // One line per channel: the key clients connect with, then the display
    // name in brackets, e.g. "scribblechat_channel (ScribbleChat)".
    std::string names();

    size_t size();

private:
    using ChannelMap = std::map<std::string, std::unique_ptr<ManagedChannel>>;

    // The channels, copied under the lock. Channels are never removed while
    // the registry lives, so the pointers stay valid after it is released.
    std::vector<ManagedChannel *> snapshot();

    std::mutex lock;
    ChannelMap channels;
};

}  // namespace scribble

#endif

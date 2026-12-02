#ifndef CHANNEL_REGISTRY_HEADER
#define CHANNEL_REGISTRY_HEADER

#include <map>
#include <mutex>
#include <string>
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

    // Stops and deletes every channel.
    ~ChannelRegistry() override;

    // Takes ownership. Returns false (and deletes `channel`) if the key is
    // already registered.
    bool add(const std::string &key, ManagedChannel *channel);

    // Returns NULL if there is no channel with this key. Channels are not
    // removed while the registry lives, so the pointer stays valid.
    ManagedChannel *find(const std::string &key);

    // ChannelDirectory
    bool exists(const std::string &channel) override;
    bool route(const std::string &channel, Connection *connection) override;

    void beatAll();
    void stopAll();
    int usersConnected();

    // Channel display names, one per line.
    std::string names();

    size_t size();

private:
    using ChannelMap = std::map<std::string, ManagedChannel *>;
    std::mutex lock;
    ChannelMap channels;
};

}  // namespace scribble

#endif

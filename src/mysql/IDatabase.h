#ifndef IDATABASE_HEADER
#define IDATABASE_HEADER

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace scribble {

struct ChannelRecord {
    int id = 0;
    std::string name;
    std::string channel;
    std::string script;
};

class IDatabase {
public:
    IDatabase() = default;
    virtual ~IDatabase() = default;

    IDatabase(const IDatabase&) = delete;
    IDatabase& operator=(const IDatabase&) = delete;
    IDatabase(IDatabase&&) = delete;
    IDatabase& operator=(IDatabase&&) = delete;

    virtual bool connect(std::string_view host, std::string_view username,
                         std::string_view password, std::string_view database,
                         std::uint16_t port = 3306) = 0;
    virtual void disconnect() = 0;
    virtual bool query(std::string_view q) = 0;
    virtual bool exec(std::string_view q) = 0;
    virtual bool update(std::string_view q) = 0;
    [[nodiscard]] virtual bool hasNext() const = 0;
    [[nodiscard]] virtual std::vector<std::string> next() = 0;
};

class IChannelRepository {
public:
    IChannelRepository() = default;
    virtual ~IChannelRepository() = default;

    IChannelRepository(const IChannelRepository&) = delete;
    IChannelRepository& operator=(const IChannelRepository&) = delete;
    IChannelRepository(IChannelRepository&&) = delete;
    IChannelRepository& operator=(IChannelRepository&&) = delete;

    [[nodiscard]] virtual std::optional<std::vector<ChannelRecord>>
    fetchChannels() = 0;
};

}  // namespace scribble

#endif

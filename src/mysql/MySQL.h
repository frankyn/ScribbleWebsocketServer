#ifndef MYSQL_HEADER
#define MYSQL_HEADER

#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../common/ILogger.h"
#include "IDatabase.h"

struct MYSQL;

namespace scribble {

class MySQL final : public IDatabase {
public:
    explicit MySQL(ILogger& logger);
    ~MySQL() override;

    MySQL(const MySQL&) = delete;
    MySQL& operator=(const MySQL&) = delete;
    MySQL(MySQL&&) = delete;
    MySQL& operator=(MySQL&&) = delete;

    void log(std::string_view msg);

    bool connect(std::string_view host, std::string_view username,
                 std::string_view password, std::string_view database,
                 std::uint16_t port = 3306) override;
    void disconnect() override;
    bool query(std::string_view q) override;
    bool exec(std::string_view q) override;
    bool update(std::string_view q) override;
    [[nodiscard]] bool hasNext() const override;
    [[nodiscard]] std::vector<std::string> next() override;

private:
    ILogger& logger_;
    mutable std::mutex mutex_;
    MYSQL* connection_ = nullptr;
    bool isOpenDB_ = false;
    std::uint64_t affectedRows_ = 0;
    std::deque<std::vector<std::string>> tableResults_;
};

class MySQLChannelRepository final : public IChannelRepository {
public:
    MySQLChannelRepository(IDatabase& db, ILogger& logger);

    [[nodiscard]] std::optional<std::vector<ChannelRecord>> fetchChannels()
        override;

private:
    IDatabase& db_;
    ILogger& logger_;
};

}  // namespace scribble

#endif

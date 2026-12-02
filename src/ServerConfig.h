#ifndef SERVER_CONFIG_HEADER
#define SERVER_CONFIG_HEADER

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

#include "scriptloader/IScriptLoader.h"

namespace scribble {

struct ServerConfig {
    int connectionQueue = 10;
    std::size_t channelSelectors = 5;
    std::chrono::seconds scriptUpdateDelay{30};
    std::chrono::milliseconds beatInterval{250};
    std::uint16_t port = 1035;
    std::size_t maxConnectionsPerChannel = 1000;

    std::string dbHost;
    std::string dbUsername;
    std::string dbPassword;
    std::string dbDatabase;
    std::uint16_t dbPort = 3306;
};

class IConfigLoader {
public:
    IConfigLoader() = default;
    virtual ~IConfigLoader() = default;

    IConfigLoader(const IConfigLoader&) = delete;
    IConfigLoader& operator=(const IConfigLoader&) = delete;
    IConfigLoader(IConfigLoader&&) = delete;
    IConfigLoader& operator=(IConfigLoader&&) = delete;

    [[nodiscard]] virtual std::optional<ServerConfig> load(
        std::string_view path) = 0;
};

class ScriptConfigLoader final : public IConfigLoader {
public:
    explicit ScriptConfigLoader(IScriptLoader& scriptLoader)
        : scriptLoader_(scriptLoader) {}

    [[nodiscard]] std::optional<ServerConfig> load(
        std::string_view path) override {
        if (!scriptLoader_.load(path) || !scriptLoader_.focusVar("config")) {
            return std::nullopt;
        }

        ServerConfig cfg;
        if (const int q = scriptLoader_.getTableValue_int("connection_queue");
            q > 0) {
            cfg.connectionQueue = q;
        }
        if (const int sel =
                scriptLoader_.getTableValue_int("channel_selectors");
            sel > 0) {
            cfg.channelSelectors = static_cast<std::size_t>(sel);
        }
        if (const int delay =
                scriptLoader_.getTableValue_int("script_update_delay");
            delay >= 0) {
            cfg.scriptUpdateDelay = std::chrono::seconds(delay);
        }
        if (const int p = scriptLoader_.getTableValue_int("port");
            p >= 0 && p <= std::numeric_limits<std::uint16_t>::max()) {
            cfg.port = static_cast<std::uint16_t>(p);
        }

        cfg.dbHost = scriptLoader_.getTableValue_str("db_host");
        cfg.dbUsername = scriptLoader_.getTableValue_str("db_username");
        cfg.dbPassword = scriptLoader_.getTableValue_str("db_password");
        cfg.dbDatabase = scriptLoader_.getTableValue_str("db_database");
        return cfg;
    }

private:
    IScriptLoader& scriptLoader_;
};

}  // namespace scribble

#endif

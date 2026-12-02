#include "ServerConfig.h"
#include "./scriptloader/ScriptLoader.h"

namespace scribble {

bool loadServerConfig(const std::string &path, ServerConfig &config) {
    ScriptLoader lua;
    lua.load(path);
    lua.focusVar("config");
    config.connectionQueue = lua.getTableValue_int("connection_queue");
    config.channelSelectors = lua.getTableValue_int("channel_selectors");
    config.scriptUpdateDelay = lua.getTableValue_int("script_update_delay");
    config.port = lua.getTableValue_int("port");
    // Optional: getTableValue_int returns -1 when the key is missing.
    int beatInterval = lua.getTableValue_int("beat_interval_ms");
    if (beatInterval != -1) {
        config.beatIntervalMs = beatInterval;
    }
    config.dbHost = lua.getTableValue_str("db_host");
    config.dbUsername = lua.getTableValue_str("db_username");
    config.dbPassword = lua.getTableValue_str("db_password");
    config.dbDatabase = lua.getTableValue_str("db_database");
    return config.connectionQueue >= 0 && config.channelSelectors > 0 &&
           config.scriptUpdateDelay >= 0 && config.port > 0 && config.port <= 65535 &&
           config.beatIntervalMs > 0;
}

}  // namespace scribble

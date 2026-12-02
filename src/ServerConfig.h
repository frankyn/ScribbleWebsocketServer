#ifndef SERVER_CONFIG_HEADER
#define SERVER_CONFIG_HEADER

#include <string>

namespace scribble {

/*
    ServerConfig:
        Settings read from config/config.lua (see config.lua.example).
*/
struct ServerConfig {
    int port;
    int connectionQueue;     // listen() backlog
    int channelSelectors;    // number of handshake threads
    int scriptUpdateDelay;   // seconds between channel/script syncs
    int beatIntervalMs = 1000;  // milliseconds between onBeat calls (optional)

    std::string dbHost;
    std::string dbUsername;
    std::string dbPassword;
    std::string dbDatabase;
};

// Reads the `config` table from a Lua file. Returns false if a required
// number is missing.
bool loadServerConfig(const std::string &path, ServerConfig &config);

}  // namespace scribble

#endif

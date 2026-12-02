#include <iostream>
#include <string>
#include <vector>
#include "./common/Logger.h"
#include "./mysql/MySQL.h"
#include "./protocols/rfc_6455/RFC_6455.h"
#include "ChannelLuaBindings.h"
#include "ChannelRegistry.h"
#include "ChannelSynchronizer.h"
#include "Console.h"
#include "DatabaseChannelSource.h"
#include "Server.h"
#include "ServerConfig.h"

using namespace scribble;

/*
    Composition root: the only place that picks concrete implementations
    (MySQL, Lua, RFC 6455) and wires them together.
*/
int main() {
    ServerConfig config;
    if (!loadServerConfig("config/config.lua", config)) {
        std::cerr << "Scribble: invalid or missing config/config.lua" << std::endl;
        return 1;
    }
    MySQL database;
    if (!database.connect(config.dbHost, config.dbUsername,
                          config.dbPassword, config.dbDatabase)) {
        std::cerr << "Scribble: unable to connect to the database" << std::endl;
        return 1;
    }
    DatabaseChannelSource channelSource(database);
    LuaChannelFactory channelFactory(std::vector<std::string>(1, "lualibs/json.lua"));
    ChannelRegistry registry;
    ChannelSynchronizer synchronizer(channelSource, channelFactory, registry,
                                     std::chrono::seconds(config.scriptUpdateDelay));
    RFC_6455_Factory protocols;
    Server server(config, registry, synchronizer, protocols);
    if (!server.start()) {
        std::cerr << "Scribble: unable to start the server" << std::endl;
        return 1;
    }
    ServerStatus &status = server;
    Console console(std::cin, std::cout);
    console.addCommand("connected", "connected user count", [&status](std::ostream &out) {
        out << "Connected: " << status.usersConnected() << std::endl;
    });
    console.addCommand("channels", "list of channels: connect ID (display name)", [&status](std::ostream &out) {
        out << "Available Channels:\n" << status.availableChannels() << std::endl;
    });
    console.run();
    // Shutdown Listening server
    std::cout << "Scribble is shutting down." << std::endl;
    server.stop();
    return 0;
}

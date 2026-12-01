#include <iostream>
#include <string>

#include "./Console.h"
#include "./ListenerClass.h"
#include "./ServerConfig.h"
#include "./common/EpollPoller.h"
#include "./common/Logger.h"
#include "./common/TCPListener.h"
#include "./mysql/MySQL.h"
#include "./protocols/rfc_6455/RFC_6455.h"
#include "./scriptloader/ScriptLoader.h"

using namespace scribble;

int main() {
    Logger logger("logs/logger.txt");

    ScriptLoader configScript(logger);
    ScriptConfigLoader configLoader(configScript);
    const auto configOpt = configLoader.load("config/config.lua");
    if (!configOpt) {
        std::cerr << "Failed to load config/config.lua\n";
        return 1;
    }

    const ServerConfig& config = *configOpt;
    MySQL appDB(logger);
    if (!appDB.connect(config.dbHost, config.dbUsername, config.dbPassword,
                       config.dbDatabase, config.dbPort)) {
        std::cerr << "Failed to connect to MySQL database at " << config.dbHost
                  << '\n';
        return 1;
    }

    MySQLChannelRepository channelRepo(appDB, logger);
    ScriptLoaderFactory scriptFactory(logger, "lualibs/json.lua");
    EpollPollerFactory pollerFactory(logger);
    ChannelRegistry channelRegistry(scriptFactory, pollerFactory, logger,
                                    config.maxConnectionsPerChannel);

    TCPListener listenerSocket(logger);
    const RFC_6455Factory protocolFactory;

    ListenerClass listener(config, listenerSocket, channelRepo, channelRegistry,
                           protocolFactory, logger);
    if (!listener.start()) {
        std::cerr << "Failed to start Scribble on port " << config.port << '\n';
        return 1;
    }

    Console console(std::cin, std::cout);
    console.addCommand("connected", "connected user count",
                       [&listener](std::ostream& out) {
                           out << "Connected: " << listener.usersConnected()
                               << '\n';
                       });
    console.addCommand("channels", "list of channels",
                       [&listener](std::ostream& out) {
                           out << "Available Channels:\n"
                               << listener.availableChannels() << '\n';
                       });
    console.run();

    std::cout << "Scribble is shutting down.\n";
    listener.setStatus(0);
    return 0;
}

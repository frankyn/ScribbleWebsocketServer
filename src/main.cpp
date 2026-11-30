#include <iostream>
#include <string>

#include "./ListenerClass.h"
#include "./ServerConfig.h"
#include "./common/EpollPoller.h"
#include "./common/Logger.h"
#include "./common/TCPListener.h"
#include "./mysql/MySQL.h"
#include "./protocols/rfc_6455/RFC_6455.h"
#include "./scriptloader/ScriptLoader.h"

namespace {

void runConsole(ListenerClass& listener, std::istream& in, std::ostream& out) {
    std::string consoleInput;

    while (true) {
        out << "Console: ";
        if (!(in >> consoleInput) || consoleInput == "quit") {
            break;
        }

        if (consoleInput == "connected") {
            out << "Connected: " << listener.usersConnected() << '\n';
        } else if (consoleInput == "channels") {
            out << "Available Channels:\n"
                << listener.availableChannels() << '\n';
        } else if (consoleInput == "help") {
            out << "Commands:\n"
                << "help - list of commands\n"
                << "connected - connected user count\n"
                << "channels - list of channels\n"
                << "quit - exit program\n\n";
        } else {
            out << '\'' << consoleInput
                << "' not a valid command. For list of commands type in "
                   "'help'\n";
        }
    }

    out << "Scribble is shutting down.\n";
    listener.setStatus(0);
}

}  // namespace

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

    runConsole(listener, std::cin, std::cout);
    return 0;
}

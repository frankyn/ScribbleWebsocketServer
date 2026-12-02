#include <sys/epoll.h>
#include <iostream>
#include <list>
#include <map>
#include <ctime>

#include "./common/TCPListener.h"
#include "./common/ThreadClass.h"
#include "./mysql/MySQL.h"
#include "./Connection.h"
#include "./ConnectionsWaiting.h"
#include "./ChannelSelector.h"
#include "./Channel.h"
#include "./ChannelLuaBindings.h"
#include "./scriptloader/ScriptLoader.h"

#ifndef LISTENER_HEADER
#define LISTERER_HEADER

class ListenerClass : public ThreadClass {
public:
    ListenerClass();

    void handleConnection(int);

    ~ListenerClass();

    void setStatus(int);

    int usersConnected();

    std::string availableChannels();

    int checkForUpdates();

private:
    void Setup();

    void Execute(void *);

    void doBeat();

    // Temporary adapter until Server replaces ListenerClass.
    void addChannel(const std::vector<std::string> &row);

    int incomingFD, maxSelectors, status, queue, port;

    int elapseUpdateCheck;
    time_t lastUpdateCheck;

    LuaChannelFactory channelFactory;
    std::map<std::string, ManagedChannel *> channels; //Only one channel for now
    ConnectionsWaiting connectionsWaiting;
    ChannelSelector **chselect;

    ScriptLoader config;

    MySQL appDB;
    TCPListener listenerSocket;
};

#endif

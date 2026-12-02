#ifndef CHANNEL_LUA_BINDINGS_HEADER
#define CHANNEL_LUA_BINDINGS_HEADER

#include "./scriptloader/ScriptLoader.h"
#include "ChannelInterfaces.h"

namespace scribble {

/*
    ChannelLuaBindings:
        Exposes ChannelActions to a Lua script as global functions:

            log(message)
            broadcast(fromID, message)
            sendTo(connectionID, message)
            disconnectUser(connectionID)

        The bindings depend on the ChannelActions interface, not on Channel.
*/
class ChannelLuaBindings {
public:
    // `actions` must outlive the script.
    static void install(ScriptLoader &script, ChannelActions *actions);

private:
    static int luaLog(lua_State *);
    static int luaBroadcast(lua_State *);
    static int luaSendTo(lua_State *);
    static int luaDisconnectUser(lua_State *);
};

/*
    LuaChannelFactory:
        Builds a Channel driven by a Lua script with the bindings above and
        the given helper libraries (e.g. lualibs/json.lua) loaded.
*/
class LuaChannelFactory : public ChannelFactory {
public:
    explicit LuaChannelFactory(const std::vector<std::string> &libraryPaths);
    std::unique_ptr<ManagedChannel> create(const ChannelRecord &record) override;

private:
    std::vector<std::string> libraries;
};

}  // namespace scribble

#endif

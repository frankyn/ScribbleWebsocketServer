#include "ChannelLuaBindings.h"
#include "Channel.h"

namespace {
    ChannelActions *actionsFrom(lua_State *state) {
        return (ChannelActions *) lua_touserdata(state, lua_upvalueindex(1));
    }

    // lua_tostring returns NULL for non-string arguments.
    std::string stringArg(lua_State *state, int index) {
        const char *value = lua_tostring(state, index);
        return value ? value : "";
    }
}

void ChannelLuaBindings::install(ScriptLoader &script, ChannelActions *actions) {
    script.addProc(&ChannelLuaBindings::luaLog, (void *) actions, "log");
    script.addProc(&ChannelLuaBindings::luaBroadcast, (void *) actions, "broadcast");
    script.addProc(&ChannelLuaBindings::luaDisconnectUser, (void *) actions, "disconnectUser");
    script.addProc(&ChannelLuaBindings::luaSendTo, (void *) actions, "sendTo");
}

int ChannelLuaBindings::luaLog(lua_State *state) {
    Log("Lua: " + stringArg(state, -1));
    return 0;
}

int ChannelLuaBindings::luaBroadcast(lua_State *state) {
    actionsFrom(state)->broadcast(stringArg(state, 1), stringArg(state, 2));
    return 0;
}

int ChannelLuaBindings::luaSendTo(lua_State *state) {
    actionsFrom(state)->sendTo(stringArg(state, 1), stringArg(state, 2));
    return 0;
}

int ChannelLuaBindings::luaDisconnectUser(lua_State *state) {
    actionsFrom(state)->disconnect(stringArg(state, -1));
    return 0;
}

LuaChannelFactory::LuaChannelFactory(const std::vector<std::string> &libraries)
        : libraries(libraries) {
}

ManagedChannel *LuaChannelFactory::create(const ChannelRecord &record) {
    ScriptLoader *script = new ScriptLoader();
    for (size_t i = 0; i < libraries.size(); ++i) {
        script->loadLib(libraries[i]);
    }

    Channel *channel = new Channel(record, script);
    ChannelLuaBindings::install(*script, channel);
    return channel;
}

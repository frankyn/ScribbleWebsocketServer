#include <memory>
#include "ChannelLuaBindings.h"
#include "Channel.h"

namespace scribble {

namespace {
    ChannelActions *actionsFrom(lua_State *state) {
        return static_cast<ChannelActions *>(lua_touserdata(state, lua_upvalueindex(1)));
    }

    // Argument `index` (1 = first) as a string. Positive indexes, so extra
    // arguments are ignored. lua_tostring returns NULL for non-strings.
    std::string stringArg(lua_State *state, int index) {
        const char *value = lua_tostring(state, index);
        return value ? value : "";
    }
}

void ChannelLuaBindings::install(ScriptLoader &script, ChannelActions *actions) {
    script.addProc(&ChannelLuaBindings::luaLog, actions, "log");
    script.addProc(&ChannelLuaBindings::luaBroadcast, actions, "broadcast");
    script.addProc(&ChannelLuaBindings::luaDisconnectUser, actions, "disconnectUser");
    script.addProc(&ChannelLuaBindings::luaSendTo, actions, "sendTo");
}

int ChannelLuaBindings::luaLog(lua_State *state) {
    Log("Lua: " + stringArg(state, 1));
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
    actionsFrom(state)->disconnect(stringArg(state, 1));
    return 0;
}

LuaChannelFactory::LuaChannelFactory(const std::vector<std::string> &libraryPaths)
        : libraries(libraryPaths) {
}

std::unique_ptr<ManagedChannel> LuaChannelFactory::create(const ChannelRecord &record) {
    auto script = std::make_unique<ScriptLoader>();
    for (const auto &library : libraries) {
        script->loadLib(library);
    }
    // The bindings keep non-owning pointers: the channel owns the script.
    ScriptLoader &lua = *script;
    auto channel = std::make_unique<Channel>(record, std::move(script));
    ChannelLuaBindings::install(lua, channel.get());
    return channel;
}

}  // namespace scribble

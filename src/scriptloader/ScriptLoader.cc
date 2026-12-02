#include "ScriptLoader.h"

#include <cstddef>
#include <utility>

namespace scribble {

namespace {

std::string_view readLuaArg(lua_State* state, int index) {
    std::size_t len = 0;
    const char* str = lua_tolstring(state, index, &len);
    if (str == nullptr) {
        return {};
    }
    return {str, len};
}

IScriptHost* hostFromUpvalue(lua_State* state) {
    return static_cast<IScriptHost*>(lua_touserdata(state, lua_upvalueindex(1)));
}

}  // namespace

ScriptLoader::ScriptLoader(ILogger& logger) : logger_(logger) {
    if (m_state.isValid()) {
        luaL_openlibs(m_state.get());
    } else {
        logger_.print("ScriptLoader: failed to initialize Lua state");
    }
}

void ScriptLoader::bindHost(IScriptHost& host) {
    addProc(&ScriptLoader::luaLog, &host, "log");
    addProc(&ScriptLoader::luaBroadcast, &host, "broadcast");
    addProc(&ScriptLoader::luaDisconnectUser, &host, "disconnectUser");
    addProc(&ScriptLoader::luaSendTo, &host, "sendTo");
}

std::string ScriptLoader::popError() {
    const char* err = lua_tostring(m_state.get(), -1);
    std::string message =
        (err != nullptr) ? std::string(err) : "unrecognized Lua error";
    lua_pop(m_state.get(), 1);
    return message;
}

bool ScriptLoader::load(std::string_view filename) {
    if (!m_state.isValid()) {
        return false;
    }
    const std::string path(filename);
    logger_.print("ScriptLoader: LOAD " + path);

    if (luaL_loadfile(m_state.get(), path.c_str()) != 0 ||
        lua_pcall(m_state.get(), 0, 0, 0) != 0) {
        logger_.print("ScriptLoader: LOAD ERROR " + popError());
        return false;
    }
    return true;
}

bool ScriptLoader::loadText(std::string_view script) {
    if (!m_state.isValid()) {
        return false;
    }
    logger_.print("ScriptLoader: SCRIPT [Not provided due to length]");

    if (luaL_loadbuffer(m_state.get(), script.data(), script.size(),
                        "channel_script") != 0 ||
        lua_pcall(m_state.get(), 0, 0, 0) != 0) {
        logger_.print("ScriptLoader: LOAD ERROR " + popError());
        return false;
    }
    return true;
}

bool ScriptLoader::loadLib(std::string_view filename) {
    if (!m_state.isValid()) {
        return false;
    }
    const std::string path(filename);
    logger_.print("ScriptLoader: LOAD LIB " + path);

    if (luaL_loadfile(m_state.get(), path.c_str()) != 0 ||
        lua_pcall(m_state.get(), 0, 0, 0) != 0) {
        logger_.print("ScriptLoader: LOAD LIB ERROR " + popError());
        return false;
    }
    return true;
}

int ScriptLoader::addProc(lua_CFunction fn, void* arg,
                          std::string_view fnName) {
    if (!m_state.isValid()) {
        return 0;
    }
    const std::string name(fnName);
    logger_.print("ScriptLoader: REGISTER " + name);
    lua_pushlightuserdata(m_state.get(), arg);
    lua_pushcclosure(m_state.get(), fn, 1);
    lua_setglobal(m_state.get(), name.c_str());
    return 1;
}

bool ScriptLoader::call(std::string_view funcName) {
    if (!m_state.isValid()) {
        return false;
    }
    const std::string name(funcName);
    logger_.print("ScriptLoader: CALL " + name);

    lua_getglobal(m_state.get(), name.c_str());
    if (!lua_isfunction(m_state.get(), -1)) {
        lua_pop(m_state.get(), 1);
        return false;
    }

    if (lua_pcall(m_state.get(), 0, 0, 0) != 0) {
        logger_.print("ScriptLoader: CALL ERROR " + popError());
        return false;
    }
    return true;
}

bool ScriptLoader::call(std::string_view funcName, const SLArg& args) {
    if (!m_state.isValid()) {
        return false;
    }
    const std::string name(funcName);
    logger_.print("ScriptLoader: CALL " + name + " (..args..)");

    lua_getglobal(m_state.get(), name.c_str());
    if (!lua_isfunction(m_state.get(), -1)) {
        lua_pop(m_state.get(), 1);
        return false;
    }

    for (const auto& arg : args) {
        lua_pushlstring(m_state.get(), arg.data(), arg.size());
    }

    if (lua_pcall(m_state.get(), static_cast<int>(args.size()), 0, 0) != 0) {
        logger_.print("ScriptLoader: CALL ERROR " + popError());
        return false;
    }
    return true;
}

bool ScriptLoader::focusVar(std::string_view varName) {
    if (!m_state.isValid()) {
        return false;
    }
    if (hasFocusedTable_) {
        lua_pop(m_state.get(), 1);
        hasFocusedTable_ = false;
    }

    const std::string name(varName);
    lua_getglobal(m_state.get(), name.c_str());
    if (!lua_istable(m_state.get(), -1)) {
        lua_pop(m_state.get(), 1);
        logger_.print("ScriptLoader: Value not found");
        return false;
    }

    hasFocusedTable_ = true;
    return true;
}

std::string ScriptLoader::getTableValue_str(std::string_view key) {
    std::string result;
    if (!m_state.isValid() || !hasFocusedTable_) {
        return result;
    }

    const std::string keyStr(key);
    lua_getfield(m_state.get(), -1, keyStr.c_str());
    if (lua_isstring(m_state.get(), -1) == 0) {
        lua_pop(m_state.get(), 1);
        logger_.print("ScriptLoader: value not a string");
        return result;
    }

    std::size_t len = 0;
    const char* raw = lua_tolstring(m_state.get(), -1, &len);
    if (raw != nullptr) {
        result.assign(raw, len);
    }
    lua_pop(m_state.get(), 1);
    return result;
}

int ScriptLoader::getTableValue_int(std::string_view key) {
    if (!m_state.isValid() || !hasFocusedTable_) {
        return -1;
    }

    const std::string keyStr(key);
    lua_getfield(m_state.get(), -1, keyStr.c_str());
    if (lua_isnumber(m_state.get(), -1) == 0) {
        lua_pop(m_state.get(), 1);
        logger_.print("ScriptLoader: value not a number");
        return -1;
    }

    const auto result = static_cast<int>(lua_tointeger(m_state.get(), -1));
    lua_pop(m_state.get(), 1);
    return result;
}

int ScriptLoader::getValue_int(std::string_view key) {
    if (!m_state.isValid()) {
        return -1;
    }

    const std::string keyStr(key);
    lua_getglobal(m_state.get(), keyStr.c_str());
    if (lua_isnumber(m_state.get(), -1) == 0) {
        lua_pop(m_state.get(), 1);
        logger_.print("ScriptLoader: value not a number");
        return -1;
    }

    const auto result = static_cast<int>(lua_tointeger(m_state.get(), -1));
    lua_pop(m_state.get(), 1);
    return result;
}

int ScriptLoader::luaBroadcast(lua_State* state) {
    if (auto* host = hostFromUpvalue(state); host != nullptr) {
        host->broadcast(readLuaArg(state, 1), readLuaArg(state, 2));
    }
    return 0;
}

int ScriptLoader::luaDisconnectUser(lua_State* state) {
    if (auto* host = hostFromUpvalue(state); host != nullptr) {
        host->removeConnection(readLuaArg(state, 1));
    }
    return 0;
}

int ScriptLoader::luaSendTo(lua_State* state) {
    if (auto* host = hostFromUpvalue(state); host != nullptr) {
        host->sendTo(readLuaArg(state, 1), readLuaArg(state, 2));
    }
    return 0;
}

int ScriptLoader::luaLog(lua_State* state) {
    if (auto* host = hostFromUpvalue(state); host != nullptr) {
        host->logFromScript(readLuaArg(state, 1));
    }
    return 0;
}

ScriptLoaderFactory::ScriptLoaderFactory(ILogger& logger,
                                         std::string preloadLib)
    : logger_(logger), preloadLib_(std::move(preloadLib)) {}

std::unique_ptr<IScriptLoader> ScriptLoaderFactory::create() {
    auto loader = std::make_unique<ScriptLoader>(logger_);
    if (!preloadLib_.empty()) {
        loader->loadLib(preloadLib_);
    }
    return loader;
}

}  // namespace scribble

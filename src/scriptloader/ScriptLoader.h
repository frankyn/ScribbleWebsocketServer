#ifndef SCRIPT_LOADER_HEADER
#define SCRIPT_LOADER_HEADER

#include <memory>
#include <string>
#include <string_view>

extern "C" {
#include <lua5.1/lauxlib.h>
#include <lua5.1/lua.h>
#include <lua5.1/lualib.h>
}

#include "../common/ILogger.h"
#include "IScriptLoader.h"

namespace scribble {

class Lua_State {
public:
    Lua_State() : m_state(luaL_newstate()) {}

    ~Lua_State() {
        if (m_state != nullptr) {
            lua_close(m_state);
        }
    }

    Lua_State(const Lua_State&) = delete;
    Lua_State& operator=(const Lua_State&) = delete;
    Lua_State(Lua_State&&) = delete;
    Lua_State& operator=(Lua_State&&) = delete;

    [[nodiscard]] lua_State* get() const noexcept { return m_state; }
    [[nodiscard]] bool isValid() const noexcept { return m_state != nullptr; }

private:
    lua_State* m_state = nullptr;
};

class ScriptLoader final : public IScriptLoader {
public:
    explicit ScriptLoader(ILogger& logger);
    ~ScriptLoader() override = default;

    ScriptLoader(const ScriptLoader&) = delete;
    ScriptLoader& operator=(const ScriptLoader&) = delete;
    ScriptLoader(ScriptLoader&&) = delete;
    ScriptLoader& operator=(ScriptLoader&&) = delete;

    void bindHost(IScriptHost& host) override;

    bool call(std::string_view funcName) override;
    bool call(std::string_view funcName, const SLArg& args) override;
    bool focusVar(std::string_view varName) override;
    bool load(std::string_view filename) override;
    bool loadText(std::string_view script) override;
    bool loadLib(std::string_view filename) override;

    int addProc(lua_CFunction fn, void* arg, std::string_view fnName);

    [[nodiscard]] int getTableValue_int(std::string_view key) override;
    [[nodiscard]] int getValue_int(std::string_view key) override;
    [[nodiscard]] std::string getTableValue_str(std::string_view key) override;

private:
    static int luaBroadcast(lua_State* state);
    static int luaDisconnectUser(lua_State* state);
    static int luaSendTo(lua_State* state);
    static int luaLog(lua_State* state);

    std::string popError();

    ILogger& logger_;
    Lua_State m_state;
    bool hasFocusedTable_ = false;
};

class ScriptLoaderFactory final : public IScriptLoaderFactory {
public:
    explicit ScriptLoaderFactory(ILogger& logger,
                                 std::string preloadLib = "lualibs/json.lua");

    [[nodiscard]] std::unique_ptr<IScriptLoader> create() override;

private:
    ILogger& logger_;
    std::string preloadLib_;
};

}  // namespace scribble

#endif

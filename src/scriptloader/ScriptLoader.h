#include <iostream>
#include <string>
#include <list>
#include "../common/Logger.h"
#include "ScriptEngine.h"

extern "C" {
#include <lua5.1/lua.h>
#include <lua5.1/lualib.h>
#include <lua5.1/lauxlib.h>
}

#ifndef SCRIPT_LOADER_HEADER
#define SCRIPT_LOADER_HEADER

namespace scribble {

class Lua_State {
public:
    Lua_State() : m_state(lua_open()) {}

    ~Lua_State() { lua_close(m_state); }

    inline operator lua_State *() { return m_state; }

private:
    lua_State *m_state;
};

/*
    ScriptLoader:
        Lua 5.1 implementation of ScriptEngine. Also reads Lua tables, which is
        how the server configuration file is loaded.
*/
class ScriptLoader : public ScriptEngine {
public:
    ScriptLoader();
    ~ScriptLoader() override;
    void call(const std::string &) override;
    void call(const std::string &, const SLArg &) override;
    void focusVar(const std::string &);
    int load(const std::string &);
    int loadText(const std::string &) override;
    int loadLib(const std::string &);
    int addProc(lua_CFunction, void *, const std::string &);
    int getTableValue_int(const std::string &);
    int getValue_int(const std::string &);
    std::string getTableValue_str(const std::string &);

private:
    int reportError(int, const std::string &);

    Lua_State m_state;
};

}  // namespace scribble

#endif

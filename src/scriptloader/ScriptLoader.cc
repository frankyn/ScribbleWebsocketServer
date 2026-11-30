#include "ScriptLoader.h"

namespace scribble {

ScriptLoader::ScriptLoader() {
    luaL_openlibs(m_state);
}

//Lua_State is closed by the container class (see the header file).
ScriptLoader::~ScriptLoader() = default;

// Logs the error message on top of the Lua stack and pops it, so failed
// calls do not grow the stack.
int ScriptLoader::reportError(int err_num, const std::string &context) {
    if (err_num != 0) {
        const char *msg = lua_tostring(m_state, -1);
        std::string err = msg ? msg : "";
        if (err.empty()) {
            err = "unrecongnized Lua error";
        }
        Log("ScriptLoader: " + context + " " + err);
        lua_pop(m_state, 1);
    }
    return err_num;
}

int ScriptLoader::load(const std::string &filename) {
    Log("ScriptLoader: LOAD " + filename);
    int err_num = luaL_loadfile(m_state, filename.c_str());
    if (err_num == 0) {
        err_num = lua_pcall(m_state, 0, 0, 0);
    }
    reportError(err_num, "LOAD ERROR");
    return 0;
}

int ScriptLoader::loadText(const std::string &script) {
    Log("ScriptLoader: SCRIPT [Not provided due to length]");
    int err_num = luaL_loadstring(m_state, script.c_str());
    if (err_num == 0) {
        err_num = lua_pcall(m_state, 0, 0, 0);
    }
    reportError(err_num, "LOAD ERROR");
    return 0;
}

int ScriptLoader::loadLib(const std::string &filename) {
    Log("ScriptLoader: LOAD LIB " + filename);
    reportError(luaL_dofile(m_state, filename.c_str()), "LOAD LIB ERROR");
    return 0;
}

int ScriptLoader::addProc(lua_CFunction fn,
                          void *arg,
                          const std::string &fn_name) {
    Log("ScriptLoader: REGISTER " + fn_name);
    lua_pushlightuserdata(m_state, arg);
    lua_pushcclosure(m_state, fn, 1);
    lua_setglobal(m_state, fn_name.c_str());

    return 1;
}

void ScriptLoader::call(const std::string &func_name) {
    call(func_name, SLArg());
}

void ScriptLoader::call(const std::string &func_name, const SLArg &args) {
    Log("ScriptLoader: CALL " + func_name + (args.empty() ? "" : " (..args..)"));

    lua_getglobal(m_state, func_name.c_str());

    for (auto & arg : args) {
        lua_pushstring(m_state, arg.c_str());
    }

    reportError(lua_pcall(m_state, static_cast<int>(args.size()), 0, 0), "CALL ERROR");
}

void ScriptLoader::focusVar(const std::string &var_name) {
    lua_getglobal(m_state, var_name.c_str());

    if (!lua_istable(m_state, -1)) {
        Log("ScriptLoader: Value not found");
    }
}

std::string ScriptLoader::getTableValue_str(const std::string &key) {
    std::string result;
    lua_pushstring(m_state, key.c_str());
    lua_gettable(m_state, -2);  /* get Table[key] */

    if (!lua_isstring(m_state, -1)) {
        Log ("ScriptLoader: value not a string");
    } else {
        result = lua_tostring(m_state, -1);
    }
    lua_pop(m_state, 1);  /* remove value */

    return result;
}

int ScriptLoader::getTableValue_int(const std::string &key) {
    int result = -1;

    lua_pushstring(m_state, key.c_str());
    lua_gettable(m_state, -2);  /* get Table[key] */

    if (!lua_isnumber(m_state, -1)) {
        Log ("ScriptLoader: value not a number");
    } else {
        result = static_cast<int>(lua_tonumber(m_state, -1));
    }
    lua_pop(m_state, 1);  /* remove value */

    return result;
}

int ScriptLoader::getValue_int(const std::string &key) {
    focusVar(key);

    if (!lua_isnumber(m_state, -1)) {
        Log("ScriptLoader: value not a number");
        return -1;
    }

    return static_cast<int>(lua_tonumber(m_state, -1));
}

}  // namespace scribble

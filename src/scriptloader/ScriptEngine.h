#ifndef SCRIPT_ENGINE_HEADER
#define SCRIPT_ENGINE_HEADER

#include <list>
#include <string>

typedef std::list<std::string> SLArg;

/*
    ScriptEngine:
        What a channel needs from its scripting runtime: load a script and
        call the event handlers it defines (init, onConnect, onMessage,
        onDisconnect, onBeat). Channel depends on this interface, not on Lua.
*/
class ScriptEngine {
public:
    virtual ~ScriptEngine() {}

    virtual int loadText(std::string script) = 0;

    virtual void call(std::string function) = 0;

    virtual void call(std::string function, SLArg args) = 0;
};

#endif

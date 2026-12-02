#ifndef SCRIPT_ENGINE_HEADER
#define SCRIPT_ENGINE_HEADER

#include <list>
#include <string>

namespace scribble {

using SLArg = std::list<std::string>;

/*
    ScriptEngine:
        What a channel needs from its scripting runtime: load a script and
        call the event handlers it defines (init, onConnect, onMessage,
        onDisconnect, onBeat). Channel depends on this interface, not on Lua.
*/
class ScriptEngine {
public:
    virtual ~ScriptEngine() = default;
    // Runs `script`. Returns 0 on success, non-zero if it failed to compile
    // or raised an error.
    virtual int loadText(const std::string &script) = 0;
    virtual void call(const std::string &function) = 0;
    virtual void call(const std::string &function, const SLArg &args) = 0;
};

}  // namespace scribble

#endif

#ifndef ISCRIPT_LOADER_HEADER
#define ISCRIPT_LOADER_HEADER

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace scribble {

using SLArg = std::vector<std::string>;

class IScriptHost {
public:
    IScriptHost() = default;
    virtual ~IScriptHost() = default;

    IScriptHost(const IScriptHost&) = delete;
    IScriptHost& operator=(const IScriptHost&) = delete;
    IScriptHost(IScriptHost&&) = delete;
    IScriptHost& operator=(IScriptHost&&) = delete;

    virtual int broadcast(std::string_view uid, std::string_view message) = 0;
    virtual int sendTo(std::string_view uid, std::string_view message) = 0;
    virtual void removeConnection(std::string_view uid) = 0;
    virtual void logFromScript(std::string_view message) = 0;
};

class IScriptLoader {
public:
    IScriptLoader() = default;
    virtual ~IScriptLoader() = default;

    IScriptLoader(const IScriptLoader&) = delete;
    IScriptLoader& operator=(const IScriptLoader&) = delete;
    IScriptLoader(IScriptLoader&&) = delete;
    IScriptLoader& operator=(IScriptLoader&&) = delete;

    virtual void bindHost(IScriptHost& host) = 0;
    virtual bool call(std::string_view funcName) = 0;
    virtual bool call(std::string_view funcName, const SLArg& args) = 0;
    virtual bool focusVar(std::string_view varName) = 0;
    virtual bool load(std::string_view filename) = 0;
    virtual bool loadText(std::string_view script) = 0;
    virtual bool loadLib(std::string_view filename) = 0;
    [[nodiscard]] virtual int getTableValue_int(std::string_view key) = 0;
    [[nodiscard]] virtual int getValue_int(std::string_view key) = 0;
    [[nodiscard]] virtual std::string getTableValue_str(
        std::string_view key) = 0;
};

class IScriptLoaderFactory {
public:
    IScriptLoaderFactory() = default;
    virtual ~IScriptLoaderFactory() = default;

    IScriptLoaderFactory(const IScriptLoaderFactory&) = delete;
    IScriptLoaderFactory& operator=(const IScriptLoaderFactory&) = delete;
    IScriptLoaderFactory(IScriptLoaderFactory&&) = delete;
    IScriptLoaderFactory& operator=(IScriptLoaderFactory&&) = delete;

    [[nodiscard]] virtual std::unique_ptr<IScriptLoader> create() = 0;
};

}  // namespace scribble

#endif

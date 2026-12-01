#ifndef CONSOLE_HEADER
#define CONSOLE_HEADER

#include <functional>
#include <iosfwd>
#include <string>
#include <vector>

namespace scribble {

/*
    Reads operator commands and runs the matching handler. New commands are
    registered with addCommand(); `help` and `quit` are built in. Streams are
    injected so the console can be tested.
*/
class Console {
public:
    using Handler = std::function<void(std::ostream&)>;

    Console(std::istream& in, std::ostream& out);
    ~Console() = default;

    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;
    Console(Console&&) = delete;
    Console& operator=(Console&&) = delete;

    void addCommand(std::string name, std::string description,
                    Handler handler);

    // Runs one command. Returns false when the command was `quit`.
    bool execute(const std::string& command);

    // Prompts and runs commands until `quit` or end of input.
    void run();

private:
    struct Command {
        std::string name;
        std::string description;
        Handler handler;
    };

    void printHelp();

    std::istream& in_;
    std::ostream& out_;
    std::vector<Command> commands_;
};

}  // namespace scribble

#endif

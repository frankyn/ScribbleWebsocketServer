#ifndef CONSOLE_HEADER
#define CONSOLE_HEADER

#include <functional>
#include <iostream>
#include <string>
#include <vector>

namespace scribble {

/*
    Console:
        Reads commands from an input stream and runs the matching handler.
        New commands are added with addCommand(); `help` and `quit` are
        built in. Streams are injected so the console can be tested.
*/
class Console {
public:
    using Handler = std::function<void (std::ostream &)>;
    Console(std::istream &input, std::ostream &output);
    void addCommand(const std::string &name, const std::string &description,
                    Handler handler);

    // Runs one command. Returns false when the command was `quit`.
    bool execute(const std::string &command);

    // Prompts and runs commands until `quit` or end of input.
    void run();

private:
    struct Command {
        std::string name;
        std::string description;
        Handler handler;
    };

    void printHelp();

    std::istream &in;
    std::ostream &out;
    std::vector<Command> commands;
};

}  // namespace scribble

#endif

#include "Console.h"
#include <utility>

namespace scribble {

Console::Console(std::istream &input, std::ostream &output) : in(input), out(output) {
}

void Console::addCommand(const std::string &name, const std::string &description,
                         Handler handler) {
    commands.push_back(Command{name, description, std::move(handler)});
}

bool Console::execute(const std::string &input) {
    if (input == "quit") {
        return false;
    }
    if (input == "help") {
        printHelp();
        return true;
    }
    for (auto & command : commands) {
        if (command.name == input) {
            command.handler(out);
            return true;
        }
    }
    out << "'" << input
        << "' not a valid command. For list of commands type in 'help'"
        << std::endl;
    return true;
}

void Console::run() {
    std::string input;
    while (true) {
        out << "Console: ";
        if (!(in >> input) || !execute(input)) {
            return;
        }
    }
}

void Console::printHelp() {
    out << "Commands:\n"
        << "help - list of commands\n";
    for (auto & command : commands) {
        out << command.name << " - " << command.description << "\n";
    }
    out << "quit - exit program\n" << std::endl;
}

}  // namespace scribble

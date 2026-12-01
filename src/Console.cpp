#include "Console.h"

#include <istream>
#include <ostream>
#include <utility>

namespace scribble {

Console::Console(std::istream& in, std::ostream& out) : in_(in), out_(out) {}

void Console::addCommand(std::string name, std::string description,
                         Handler handler) {
    commands_.push_back(
        Command{std::move(name), std::move(description), std::move(handler)});
}

bool Console::execute(const std::string& command) {
    if (command == "quit") {
        return false;
    }
    if (command == "help") {
        printHelp();
        return true;
    }
    for (const auto& registered : commands_) {
        if (registered.name == command) {
            registered.handler(out_);
            return true;
        }
    }
    out_ << '\'' << command
         << "' not a valid command. For list of commands type in 'help'\n";
    return true;
}

void Console::run() {
    std::string command;
    while (true) {
        out_ << "Console: ";
        if (!(in_ >> command) || !execute(command)) {
            return;
        }
    }
}

void Console::printHelp() {
    out_ << "Commands:\nhelp - list of commands\n";
    for (const auto& registered : commands_) {
        out_ << registered.name << " - " << registered.description << '\n';
    }
    out_ << "quit - exit program\n\n";
}

}  // namespace scribble

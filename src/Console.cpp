#include "Console.h"

#include <algorithm>
#include <utility>

Console::Console(std::istream& input, std::ostream& output)
    : input_(input), output_(output) {}

void Console::addCommand(std::string name, std::string description,
                         CommandHandler handler) {
    commands_.push_back(
        {std::move(name), std::move(description), std::move(handler)});
}

void Console::run() {
    std::string consoleInput;

    while (true) {
        output_ << "Console: ";
        if (!(input_ >> consoleInput) || consoleInput == "quit") {
            break;
        }

        if (consoleInput == "help") {
            printHelp();
            continue;
        }

        const auto it = std::ranges::find_if(
            commands_, [&consoleInput](const CommandEntry& entry) {
                return entry.name == consoleInput;
            });

        if (it != commands_.end()) {
            it->handler(output_);
        } else {
            output_ << '\'' << consoleInput
                    << "' not a valid command. For list of commands type in "
                       "'help'\n";
        }
    }
}

void Console::printHelp() const {
    output_ << "Commands:\n"
            << "help - list of commands\n";
    for (const auto& entry : commands_) {
        output_ << entry.name << " - " << entry.description << '\n';
    }
    output_ << "quit - exit program\n\n";
}

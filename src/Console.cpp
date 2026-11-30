#include "Console.h"

Console::Console(std::istream &in, std::ostream &out) : in(in), out(out) {
}

void Console::addCommand(const std::string &name, const std::string &description,
                         Handler handler) {
    Command command = {name, description, handler};
    commands.push_back(command);
}

bool Console::execute(const std::string &input) {
    if (input == "quit") {
        return false;
    }
    if (input == "help") {
        printHelp();
        return true;
    }
    for (size_t i = 0; i < commands.size(); ++i) {
        if (commands[i].name == input) {
            commands[i].handler(out);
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
    for (size_t i = 0; i < commands.size(); ++i) {
        out << commands[i].name << " - " << commands[i].description << "\n";
    }
    out << "quit - exit program\n" << std::endl;
}

#include <exception>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "./Console.h"

using namespace scribble;

namespace {

void check(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

bool contains(const std::string& haystack, std::string_view needle) {
    return haystack.find(needle) != std::string::npos;
}

void testRegisteredCommandRuns() {
    std::istringstream in("ping ping quit");
    std::ostringstream out;
    int calls = 0;
    Console console(in, out);
    console.addCommand("ping", "replies pong", [&calls](std::ostream& o) {
        ++calls;
        o << "pong\n";
    });
    console.run();
    check(calls == 2, "registered command should run once per input");
    check(contains(out.str(), "pong"), "handler output should reach out");
}

void testHelpListsCommands() {
    std::istringstream in("help");
    std::ostringstream out;
    Console console(in, out);
    console.addCommand("connected", "connected user count",
                       [](std::ostream&) {});
    console.run();
    check(contains(out.str(), "connected - connected user count"),
          "help should list registered commands");
    check(contains(out.str(), "quit - exit program"),
          "help should list built-in commands");
}

void testUnknownCommandAndQuit() {
    std::istringstream in("bogus quit connected");
    std::ostringstream out;
    bool ranAfterQuit = false;
    Console console(in, out);
    console.addCommand("connected", "",
                       [&ranAfterQuit](std::ostream&) { ranAfterQuit = true; });
    console.run();
    check(contains(out.str(), "'bogus' not a valid command"),
          "unknown command should be reported");
    check(!ranAfterQuit, "commands after quit must not run");
}

void testEndOfInputStops() {
    std::istringstream in;
    std::ostringstream out;
    Console console(in, out);
    console.run();
    check(console.execute("connected"), "unknown command keeps running");
    check(!console.execute("quit"), "quit stops the console");
}

}  // namespace

int main() {
    try {
        testRegisteredCommandRuns();
        testHelpListsCommands();
        testUnknownCommandAndQuit();
        testEndOfInputStops();
        std::cout << "Console tests passed\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Console unit test failed: " << ex.what() << '\n';
        return 1;
    }
}

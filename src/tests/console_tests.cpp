// Unit tests for Console: reading and running commands.
// Part of ./tests/unit_core: see unit_core.cpp.
#include "test_support.h"

#include "../Console.h"

using namespace scribble;
using namespace scribble::test;

namespace {

void consoleRunsRegisteredCommands() {
    std::istringstream in("connected quit");
    std::ostringstream out;
    Console console(in, out);
    int calls = 0;
    console.addCommand("connected", "connected user count",
                       [&calls](std::ostream &o) { ++calls; o << "Connected: 3\n"; });

    console.run();

    CHECK(calls == 1);
    CHECK(out.str().find("Connected: 3") != std::string::npos);
}

void consoleStopsReadingAtQuit() {
    std::istringstream in("quit connected");
    std::ostringstream out;
    Console console(in, out);
    int calls = 0;
    console.addCommand("connected", "connected user count",
                       [&calls](std::ostream &) { ++calls; });

    console.run();

    CHECK(calls == 0);  // input after quit is not read
}

void consoleRejectsUnknownCommands() {
    std::istringstream in("bogus quit");
    std::ostringstream out;
    Console console(in, out);

    console.run();

    CHECK(out.str().find("'bogus' not a valid command") != std::string::npos);
}

void consoleHelpListsCommands() {
    std::istringstream in("help quit");
    std::ostringstream out;
    Console console(in, out);
    console.addCommand("connected", "connected user count", [](std::ostream &) {});

    console.run();

    std::string text = out.str();
    CHECK(text.find("connected - connected user count") != std::string::npos);
    CHECK(text.find("quit - exit program") != std::string::npos);
}

}  // namespace

void runConsoleTests() {
    RUN(consoleRunsRegisteredCommands);
    RUN(consoleStopsReadingAtQuit);
    RUN(consoleRejectsUnknownCommands);
    RUN(consoleHelpListsCommands);
}

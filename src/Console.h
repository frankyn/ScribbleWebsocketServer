#ifndef CONSOLE_HEADER
#define CONSOLE_HEADER

#include <functional>
#include <istream>
#include <ostream>
#include <string>
#include <vector>

class Console {
public:
    using CommandHandler = std::function<void(std::ostream&)>;

    Console(std::istream& input, std::ostream& output);
    ~Console() = default;

    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;
    Console(Console&&) = delete;
    Console& operator=(Console&&) = delete;

    void addCommand(std::string name, std::string description,
                    CommandHandler handler);

    void run();

private:
    struct CommandEntry {
        std::string name;
        std::string description;
        CommandHandler handler;
    };

    void printHelp() const;

    std::istream& input_;
    std::ostream& output_;
    std::vector<CommandEntry> commands_;
};

#endif

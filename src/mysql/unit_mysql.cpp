#include <cstdlib>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../common/ILogger.h"
#include "MySQL.h"

using namespace scribble;

namespace {

void check(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

void runMysqlTests() {
    // NOLINTNEXTLINE(concurrency-mt-unsafe)
    const char* testHost = std::getenv("TEST_HOST");
    // NOLINTNEXTLINE(concurrency-mt-unsafe)
    const char* testUser = std::getenv("TEST_USER");
    // NOLINTNEXTLINE(concurrency-mt-unsafe)
    const char* testDatabase = std::getenv("TEST_DATABASE");
    // NOLINTNEXTLINE(concurrency-mt-unsafe)
    const char* testPass = std::getenv("TEST_PASS");

    if (testHost == nullptr || testUser == nullptr || testDatabase == nullptr) {
        std::cout
            << "unit_mysql: skipped (set TEST_HOST, TEST_USER, TEST_DATABASE)\n";
        return;
    }

    NullLogger logger;
    MySQL sql(logger);

    std::cout << "Connecting to " << testHost << " using " << testDatabase
              << " database\n";
    check(sql.connect(testHost, testUser, testPass != nullptr ? testPass : "",
                      testDatabase),
          "Opening database failed");

    check(sql.exec("DROP TABLE IF EXISTS tbl1"), "Cleanup drop failed");
    check(sql.exec("CREATE TABLE tbl1 (one INT, two INT)"),
          "Create table failed");
    check(sql.exec("INSERT INTO tbl1 (one, two) VALUES (10, 10)"),
          "Insert failed");
    check(sql.query("SELECT * FROM tbl1"), "Select failed");
    check(sql.hasNext(), "Expected results");

    const std::vector<std::string> row = sql.next();
    check(row.size() == 2 && row[0] == "10" && row[1] == "10",
          "Row integrity check failed");

    check(sql.query("DELETE FROM tbl1"), "Delete failed");
    check(sql.query("DROP TABLE IF EXISTS tbl1"), "Drop table failed");

    sql.disconnect();
    std::cout << "Finished unit testing :D\n";
}

}  // namespace

int main() {
    try {
        runMysqlTests();
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "MySQL unit test failed: " << ex.what() << '\n';
        return 1;
    }
}

/*
    Tests for the MySQL wrapper against a real MySQL server. Unlike the
    other unit tests it needs a database, named by these variables:
        TEST_HOST, TEST_USER, TEST_DATABASE, and TEST_PASS (optional)

    Build and run from src/:
        make unit && ./tests/unit_mysql
*/
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "../mysql/MySQL.h"

using namespace scribble;

// Like assert(), but always evaluated: test expressions have side effects
// and must still run in NDEBUG builds.
#define CHECK(cond)                                                           \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed"\
                      << std::endl;                                           \
            std::abort();                                                     \
        }                                                                     \
    } while (0)

int main() {
    // Read the environment first, while the program is single-threaded.
    const char *test_host = std::getenv("TEST_HOST");  // NOLINT(concurrency-mt-unsafe)
    const char *test_user = std::getenv("TEST_USER");  // NOLINT(concurrency-mt-unsafe)
    const char *test_database = std::getenv("TEST_DATABASE");  // NOLINT(concurrency-mt-unsafe)
    const char *test_pass = std::getenv("TEST_PASS");  // NOLINT(concurrency-mt-unsafe)
    if (test_host == nullptr || test_user == nullptr || test_database == nullptr) {
        std::cerr << "Set TEST_HOST, TEST_USER and TEST_DATABASE (and TEST_PASS if needed)"
                  << std::endl;
        return 1;
    }

    MySQL sql;
    std::cout << "Connecting to " << test_host << " using " << test_database
              << " database" << std::endl;
    CHECK(sql.connect(test_host, test_user, test_pass ? test_pass : "", test_database));

    std::cout << "Creating table tbl1 (one int, two int)" << std::endl;
    CHECK(sql.exec("create table tbl1 (one int, two int);") == 1);

    std::cout << "Inserting (10, 10) into tbl1" << std::endl;
    CHECK(sql.exec("insert into tbl1 (one, two) VALUES ( 10, 10 )") == 1);

    std::cout << "Reading the row back" << std::endl;
    CHECK(sql.query("select * from tbl1") == 1);
    CHECK(sql.hasNext());
    std::vector<std::string> row = sql.next();
    CHECK(row.size() == 2);
    CHECK(row[0] == "10");
    CHECK(row[1] == "10");

    std::cout << "Clearing and dropping tbl1" << std::endl;
    CHECK(sql.query("delete from tbl1") == 1);
    CHECK(sql.query("DROP TABLE IF EXISTS tbl1") == 1);

    sql.disconnect();
    std::cout << "All MySQL tests passed" << std::endl;
    return 0;
}

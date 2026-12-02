#include <iostream>
#include <string>
#include <vector>
#include <mysql/mysql.h>
#include "../common/Logger.h"
#include "Database.h"

#ifndef MYSQL_HEADER
#define MYSQL_HEADER

namespace scribble {

class MySQL : public Database {
public:
    MySQL();
    ~MySQL() override;
    void log(const std::string &);
    bool connect(const std::string &, const std::string &, const std::string &, const std::string &);
    void disconnect();
    int query(const std::string &) override;
    int exec(const std::string &) override; //alias for query
    int update(const std::string &);
    int hasNext() override;
    std::vector <std::string> next() override;

private:
    int hasNextRow;
    int affectedRows;
    bool isOpenDB;
    MYSQL connectionID;
    MYSQL_RES *result;
    MYSQL_FIELD *field;
    std::vector <std::vector<std::string>> tableResults;
};

}  // namespace scribble

#endif

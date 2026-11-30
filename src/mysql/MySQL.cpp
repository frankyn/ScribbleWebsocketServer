#include "MySQL.h"

namespace scribble {

MySQL::MySQL() {
    isOpenDB = false;
    affectedRows = 0;
    // Rows left from an earlier query must not mix with this one's.
    tableResults.clear();
    mysql_init(&connectionID);
}

MySQL::~MySQL() {
    disconnect();
}

bool MySQL::connect(const std::string &host, const std::string &username,
                    const std::string &password, const std::string &database) {
    if (mysql_real_connect(&connectionID,
                           host.c_str(),
                           username.c_str(),
                           password.c_str(),
                           database.c_str(),
                           3306,
                           nullptr,
                           0)) {
        isOpenDB = true;
        return true;
    }

    return false;
}

void MySQL::disconnect() {
    if (isOpenDB) {
        mysql_close(&connectionID);
        isOpenDB = false;
    }
}

/*Alias for update*/
int MySQL::exec(const std::string &q) {
    return update(q);
}

int MySQL::update(const std::string &q) {
    return query(q);
}

int MySQL::query(const std::string &q) {
    affectedRows = 0;

    log("QUERY:" + q);

    if (mysql_query(&connectionID, q.c_str()) == 0) {
        log("Query OK.");

        result = mysql_store_result(&connectionID);
        //Result is good
        if (result) {
            unsigned int num_fields, i;
            MYSQL_ROW row;

            num_fields = mysql_num_fields(result);
            while ((row = mysql_fetch_row(result))) {
                std::vector <std::string> val;
                for (i = 0; i < num_fields; i++) {
                    val.emplace_back(row[i] ? row[i] : "");  // NULL column
                }
                tableResults.push_back(val);
            }
            mysql_free_result(result);

        } else {
            if (mysql_field_count(&connectionID) == 0) {
                // query does not return data
                // (it was not a SELECT)
                affectedRows = static_cast<int>(mysql_affected_rows(&connectionID));
            }
            mysql_free_result(result);
        }
        return 1;
    } else {
        log("Query errored.");
        return 0;
    }
}

std::vector <std::string> MySQL::next() {
    std::vector <std::string> returnVal;
    if (tableResults.empty()) {
        return returnVal;
    }

    returnVal = tableResults.front();
    tableResults.erase(tableResults.begin());

    return returnVal;
}

int MySQL::hasNext() {
    return tableResults.size() > 0 ? 1 : 0;
}

void MySQL::log(const std::string &msg) {
    Log("MySQL: " + msg);
}

}  // namespace scribble

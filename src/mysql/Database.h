#ifndef DATABASE_HEADER
#define DATABASE_HEADER

#include <string>
#include <vector>

namespace scribble {

/*
    Database:
        Minimal query interface the server depends on. MySQL is one
        implementation; tests or another backend can provide others.

        query(): run a statement and buffer any result rows. Returns 1 on
                 success, 0 on error.
        exec():  run a statement that returns no rows.
        hasNext()/next(): read buffered rows in order.
*/
class Database {
public:
    virtual ~Database() = default;
    virtual int query(const std::string &) = 0;
    virtual int exec(const std::string &) = 0;
    virtual int hasNext() = 0;
    virtual std::vector<std::string> next() = 0;
};

}  // namespace scribble

#endif

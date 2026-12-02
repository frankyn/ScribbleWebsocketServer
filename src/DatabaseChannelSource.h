#ifndef DATABASE_CHANNEL_SOURCE_HEADER
#define DATABASE_CHANNEL_SOURCE_HEADER

#include "./mysql/Database.h"
#include "ChannelInterfaces.h"

namespace scribble {

/*
    DatabaseChannelSource:
        Reads channel definitions from the `apps` table
        (id, name, channel, script). See config/scribble.sql.
*/
class DatabaseChannelSource : public ChannelSource {
public:
    explicit DatabaseChannelSource(Database &database);
    bool loadAll(std::vector<ChannelRecord> &records) override;

private:
    Database &db;
};

}  // namespace scribble

#endif

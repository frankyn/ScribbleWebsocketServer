#include <cstdlib>
#include "DatabaseChannelSource.h"

DatabaseChannelSource::DatabaseChannelSource(Database &db) : db(db) {
}

bool DatabaseChannelSource::loadAll(std::vector<ChannelRecord> &records) {
    if (!db.query("select id, name, channel, script from apps")) {
        return false;
    }

    while (db.hasNext()) {
        std::vector<std::string> row = db.next();
        if (row.size() < 4) {
            continue;
        }
        ChannelRecord record;
        record.id = atoi(row[0].c_str());
        record.name = row[1];
        record.channel = row[2];
        record.script = row[3];
        records.push_back(record);
    }
    return true;
}

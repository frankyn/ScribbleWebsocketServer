#include <stdexcept>
#include "DatabaseChannelSource.h"
#include "./common/Logger.h"

namespace scribble {

DatabaseChannelSource::DatabaseChannelSource(Database &database) : db(database) {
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
        try {
            record.id = std::stoi(row[0]);
        } catch (const std::logic_error &) {
            Log("Listener: skipping channel with invalid id '" + row[0] + "'");
            continue;
        }
        record.name = row[1];
        record.channel = row[2];
        record.script = row[3];
        records.push_back(record);
    }
    return true;
}

}  // namespace scribble

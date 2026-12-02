#include "MySQL.h"

#include <mysql.h>

#include <charconv>
#include <memory>
#include <span>

namespace scribble {

namespace {

struct MysqlResultDeleter {
    void operator()(MYSQL_RES* res) const noexcept {
        if (res != nullptr) {
            mysql_free_result(res);
        }
    }
};

using UniqueMysqlResult = std::unique_ptr<MYSQL_RES, MysqlResultDeleter>;

}  // namespace

MySQL::MySQL(ILogger& logger)
    : logger_(logger), connection_(mysql_init(nullptr)) {}

MySQL::~MySQL() { disconnect(); }

bool MySQL::connect(std::string_view host, std::string_view username,
                    std::string_view password, std::string_view database,
                    std::uint16_t port) {
    const std::scoped_lock lock(mutex_);
    if (connection_ == nullptr) {
        connection_ = mysql_init(nullptr);
        if (connection_ == nullptr) {
            logger_.print("MySQL: mysql_init failed.");
            return false;
        }
    }

    const std::string hostStr(host);
    const std::string userStr(username);
    const std::string passStr(password);
    const std::string dbStr(database);

    if (mysql_real_connect(connection_, hostStr.c_str(), userStr.c_str(),
                           passStr.c_str(), dbStr.c_str(), port, nullptr,
                           0) != nullptr) {
        isOpenDB_ = true;
        return true;
    }

    logger_.print(std::string("MySQL: Connect failed: ") +
                  mysql_error(connection_));
    return false;
}

void MySQL::disconnect() {
    const std::scoped_lock lock(mutex_);
    if (connection_ != nullptr) {
        mysql_close(connection_);
        connection_ = nullptr;
    }
    isOpenDB_ = false;
    tableResults_.clear();
}

bool MySQL::exec(std::string_view q) { return update(q); }

bool MySQL::update(std::string_view q) { return query(q); }

bool MySQL::query(std::string_view q) {
    const std::scoped_lock lock(mutex_);
    affectedRows_ = 0;
    tableResults_.clear();

    if (!isOpenDB_ || connection_ == nullptr) {
        logger_.print("MySQL: Query attempted while disconnected.");
        return false;
    }

    logger_.print("MySQL: QUERY:" + std::string(q));

    if (mysql_real_query(connection_, q.data(), q.size()) != 0) {
        logger_.print(std::string("MySQL: Query errored: ") +
                      mysql_error(connection_));
        return false;
    }

    logger_.print("MySQL: Query OK.");
    const UniqueMysqlResult result(mysql_store_result(connection_));
    if (result) {
        const unsigned int numFields = mysql_num_fields(result.get());
        MYSQL_ROW rawRow = nullptr;
        while ((rawRow = mysql_fetch_row(result.get())) != nullptr) {
            const unsigned long* rawLengths = mysql_fetch_lengths(result.get());
            const std::span<char*> fields(rawRow, numFields);
            const std::span<const unsigned long> lengths(
                rawLengths, rawLengths != nullptr ? numFields : 0);

            std::vector<std::string> val;
            val.reserve(numFields);
            for (std::size_t i = 0; i < fields.size(); ++i) {
                if (fields[i] != nullptr) {
                    if (i < lengths.size()) {
                        val.emplace_back(fields[i], lengths[i]);
                    } else {
                        val.emplace_back(fields[i]);
                    }
                } else {
                    val.emplace_back();
                }
            }
            tableResults_.push_back(std::move(val));
        }
    } else if (mysql_field_count(connection_) == 0) {
        affectedRows_ = mysql_affected_rows(connection_);
    } else {
        logger_.print(std::string("MySQL: Result error: ") +
                      mysql_error(connection_));
        return false;
    }

    return true;
}

std::vector<std::string> MySQL::next() {
    const std::scoped_lock lock(mutex_);
    if (tableResults_.empty()) {
        return {};
    }
    auto row = std::move(tableResults_.front());
    tableResults_.pop_front();
    return row;
}

bool MySQL::hasNext() const {
    const std::scoped_lock lock(mutex_);
    return !tableResults_.empty();
}

void MySQL::log(std::string_view msg) {
    logger_.print("MySQL: " + std::string(msg));
}

MySQLChannelRepository::MySQLChannelRepository(IDatabase& db, ILogger& logger)
    : db_(db), logger_(logger) {}

std::optional<std::vector<ChannelRecord>>
MySQLChannelRepository::fetchChannels() {
    if (!db_.query("SELECT id, name, channel, script FROM apps")) {
        logger_.print("MySQLChannelRepository: failed to query apps table");
        return std::nullopt;
    }

    std::vector<ChannelRecord> records;
    while (db_.hasNext()) {
        auto row = db_.next();
        if (row.size() < 4) {
            continue;
        }
        int parsedId = 0;
        const auto& idStr = row[0];
        const auto [ptr, ec] = std::from_chars(
            std::to_address(idStr.begin()), std::to_address(idStr.end()),
            parsedId);
        if (ec != std::errc{}) {
            logger_.print("MySQLChannelRepository: invalid id: " + idStr);
            continue;
        }

        ChannelRecord rec;
        rec.id = parsedId;
        rec.name = std::move(row[1]);
        rec.channel = std::move(row[2]);
        rec.script = std::move(row[3]);
        records.push_back(std::move(rec));
    }

    return records;
}

}  // namespace scribble

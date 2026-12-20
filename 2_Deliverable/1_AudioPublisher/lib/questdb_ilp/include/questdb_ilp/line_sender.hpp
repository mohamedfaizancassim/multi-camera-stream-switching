#pragma once

#include <string>
#include <string_view>
#include <chrono>
#include <vector>
#include <optional>
#include <memory>
#include <cstdint>

namespace questdb {
namespace ingress {

class table_name {
public:
    constexpr explicit table_name(std::string_view name) noexcept : m_name(name) {}
    constexpr std::string_view view() const noexcept { return m_name; }
    std::string str() const { return std::string(m_name); }
private:
    std::string_view m_name;
};

class column_name {
public:
    constexpr explicit column_name(std::string_view name) noexcept : m_name(name) {}
    constexpr std::string_view view() const noexcept { return m_name; }
    std::string str() const { return std::string(m_name); }
private:
    std::string_view m_name;
};

namespace literals {
    inline table_name operator"" _tn(const char* str, std::size_t len) {
        return table_name(std::string_view(str, len));
    }

    inline column_name operator"" _cn(const char* str, std::size_t len) {
        return column_name(std::string_view(str, len));
    }
} // namespace literals

class timestamp_micros {
public:
    explicit timestamp_micros(int64_t micros) noexcept : m_micros(micros) {}

    static timestamp_micros now() noexcept {
        auto now = std::chrono::system_clock::now().time_since_epoch();
        return timestamp_micros(std::chrono::duration_cast<std::chrono::microseconds>(now).count());
    }

    int64_t value() const noexcept { return m_micros; }
    int64_t to_nanos() const noexcept { return m_micros * 1000LL; }

private:
    int64_t m_micros;
};

class timestamp_nanos {
public:
    explicit timestamp_nanos(int64_t nanos) noexcept : m_nanos(nanos) {}

    static timestamp_nanos now() noexcept {
        auto now = std::chrono::system_clock::now().time_since_epoch();
        return timestamp_nanos(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
    }

    int64_t value() const noexcept { return m_nanos; }
    int64_t to_nanos() const noexcept { return m_nanos; }

private:
    int64_t m_nanos;
};

class line_sender_buffer {
public:
    line_sender_buffer();

    // Table
    line_sender_buffer& table(table_name name);
    line_sender_buffer& table(std::string_view name);

    // Symbols (Tags)
    line_sender_buffer& symbol(column_name name, std::string_view value);
    line_sender_buffer& symbol(std::string_view name, std::string_view value);

    // Columns (Fields)
    line_sender_buffer& column(column_name name, double val);
    line_sender_buffer& column(column_name name, float val);
    line_sender_buffer& column(column_name name, int64_t val);
    line_sender_buffer& column(column_name name, int32_t val);
    line_sender_buffer& column(column_name name, uint64_t val);
    line_sender_buffer& column(column_name name, uint32_t val);
    line_sender_buffer& column(column_name name, bool val);
    line_sender_buffer& column(column_name name, std::string_view val);

    line_sender_buffer& column(std::string_view name, double val);
    line_sender_buffer& column(std::string_view name, float val);
    line_sender_buffer& column(std::string_view name, int64_t val);
    line_sender_buffer& column(std::string_view name, int32_t val);
    line_sender_buffer& column(std::string_view name, uint64_t val);
    line_sender_buffer& column(std::string_view name, uint32_t val);
    line_sender_buffer& column(std::string_view name, bool val);
    line_sender_buffer& column(std::string_view name, std::string_view val);

    // Row finalization with timestamp
    line_sender_buffer& at(timestamp_micros ts);
    line_sender_buffer& at(timestamp_nanos ts);
    line_sender_buffer& at_now();

    // Buffer management
    void clear();
    bool empty() const;
    std::size_t size() const;
    const std::string& get_data() const;

    // Finalizes pending row if user did not call .at()
    void finalize_pending_row();

private:
    void commit_row(std::optional<int64_t> timestamp_nanos);

    std::string m_buffer;

    // Current row state
    bool m_has_row_in_progress{false};
    std::string m_current_table;
    std::string m_current_symbols;
    std::string m_current_fields;
};

class line_sender {
public:
    static line_sender from_conf(std::string_view conf);

    line_sender(std::string host, uint16_t port);
    ~line_sender();

    line_sender(const line_sender&) = delete;
    line_sender& operator=(const line_sender&) = delete;

    line_sender(line_sender&& other) noexcept;
    line_sender& operator=(line_sender&& other) noexcept;

    line_sender_buffer new_buffer() const;

    void flush(line_sender_buffer& buffer);
    void flush();

    bool is_connected() const;
    void close();

private:
    void connect_socket();

    std::string m_host;
    uint16_t m_port{9009};
    int m_sockfd{-1};
};

} // namespace ingress
} // namespace questdb

namespace questdb_ilp = questdb::ingress;


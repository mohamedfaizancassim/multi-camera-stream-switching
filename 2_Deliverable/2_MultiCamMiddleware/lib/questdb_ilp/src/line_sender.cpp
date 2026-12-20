#include "questdb_ilp/line_sender.hpp"

#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>

#include <stdexcept>
#include <cstring>
#include <cstdio>
#include <sstream>
#include <charconv>

namespace questdb {
namespace ingress {

namespace {

void escape_tag(std::string& out, std::string_view in) {
    out.reserve(out.size() + in.size());
    for (char c : in) {
        if (c == ',' || c == '=' || c == ' ') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
}

void escape_string_value(std::string& out, std::string_view in) {
    out.reserve(out.size() + in.size() + 2);
    out.push_back('"');
    for (char c : in) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    out.push_back('"');
}

void append_field_name(std::string& out, std::string_view name, bool& has_fields) {
    if (has_fields) {
        out.push_back(',');
    }
    escape_tag(out, name);
    out.push_back('=');
    has_fields = true;
}

} // namespace

line_sender_buffer::line_sender_buffer() {
    m_buffer.reserve(4096);
}

line_sender_buffer& line_sender_buffer::table(table_name name) {
    return table(name.view());
}

line_sender_buffer& line_sender_buffer::table(std::string_view name) {
    if (m_has_row_in_progress) {
        commit_row(std::nullopt);
    }

    m_has_row_in_progress = true;
    m_current_table.clear();
    escape_tag(m_current_table, name);
    m_current_symbols.clear();
    m_current_fields.clear();
    return *this;
}

line_sender_buffer& line_sender_buffer::symbol(column_name name, std::string_view value) {
    return symbol(name.view(), value);
}

line_sender_buffer& line_sender_buffer::symbol(std::string_view name, std::string_view value) {
    if (!m_has_row_in_progress) return *this;

    m_current_symbols.push_back(',');
    escape_tag(m_current_symbols, name);
    m_current_symbols.push_back('=');
    escape_tag(m_current_symbols, value);
    return *this;
}

line_sender_buffer& line_sender_buffer::column(column_name name, double val) {
    return column(name.view(), val);
}

line_sender_buffer& line_sender_buffer::column(std::string_view name, double val) {
    if (!m_has_row_in_progress) return *this;
    bool has_fields = !m_current_fields.empty();
    append_field_name(m_current_fields, name, has_fields);
    
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.9g", val);
    // Ensure decimal point so QuestDB treats it as double if snprintf omitted .
    if (std::strchr(buf, '.') == nullptr && std::strchr(buf, 'e') == nullptr && std::strchr(buf, 'E') == nullptr) {
        m_current_fields += buf;
        m_current_fields += ".0";
    } else {
        m_current_fields += buf;
    }
    return *this;
}

line_sender_buffer& line_sender_buffer::column(column_name name, float val) {
    return column(name.view(), static_cast<double>(val));
}

line_sender_buffer& line_sender_buffer::column(std::string_view name, float val) {
    return column(name, static_cast<double>(val));
}

line_sender_buffer& line_sender_buffer::column(column_name name, int64_t val) {
    return column(name.view(), val);
}

line_sender_buffer& line_sender_buffer::column(std::string_view name, int64_t val) {
    if (!m_has_row_in_progress) return *this;
    bool has_fields = !m_current_fields.empty();
    append_field_name(m_current_fields, name, has_fields);
    m_current_fields += std::to_string(val);
    m_current_fields += 'i';
    return *this;
}

line_sender_buffer& line_sender_buffer::column(column_name name, int32_t val) {
    return column(name.view(), static_cast<int64_t>(val));
}

line_sender_buffer& line_sender_buffer::column(std::string_view name, int32_t val) {
    return column(name, static_cast<int64_t>(val));
}

line_sender_buffer& line_sender_buffer::column(column_name name, uint64_t val) {
    return column(name.view(), static_cast<int64_t>(val));
}

line_sender_buffer& line_sender_buffer::column(std::string_view name, uint64_t val) {
    return column(name, static_cast<int64_t>(val));
}

line_sender_buffer& line_sender_buffer::column(column_name name, uint32_t val) {
    return column(name.view(), static_cast<int64_t>(val));
}

line_sender_buffer& line_sender_buffer::column(std::string_view name, uint32_t val) {
    return column(name, static_cast<int64_t>(val));
}

line_sender_buffer& line_sender_buffer::column(column_name name, bool val) {
    return column(name.view(), val);
}

line_sender_buffer& line_sender_buffer::column(std::string_view name, bool val) {
    if (!m_has_row_in_progress) return *this;
    bool has_fields = !m_current_fields.empty();
    append_field_name(m_current_fields, name, has_fields);
    m_current_fields += (val ? 't' : 'f');
    return *this;
}

line_sender_buffer& line_sender_buffer::column(column_name name, std::string_view val) {
    return column(name.view(), val);
}

line_sender_buffer& line_sender_buffer::column(std::string_view name, std::string_view val) {
    if (!m_has_row_in_progress) return *this;
    bool has_fields = !m_current_fields.empty();
    append_field_name(m_current_fields, name, has_fields);
    escape_string_value(m_current_fields, val);
    return *this;
}

line_sender_buffer& line_sender_buffer::at(timestamp_micros ts) {
    commit_row(ts.to_nanos());
    return *this;
}

line_sender_buffer& line_sender_buffer::at(timestamp_nanos ts) {
    commit_row(ts.to_nanos());
    return *this;
}

line_sender_buffer& line_sender_buffer::at_now() {
    commit_row(timestamp_nanos::now().to_nanos());
    return *this;
}

void line_sender_buffer::commit_row(std::optional<int64_t> timestamp_nanos) {
    if (!m_has_row_in_progress || m_current_table.empty() || m_current_fields.empty()) {
        m_has_row_in_progress = false;
        return;
    }

    m_buffer += m_current_table;
    m_buffer += m_current_symbols;
    m_buffer += ' ';
    m_buffer += m_current_fields;

    if (timestamp_nanos.has_value()) {
        m_buffer += ' ';
        m_buffer += std::to_string(timestamp_nanos.value());
    }
    m_buffer += '\n';

    m_has_row_in_progress = false;
    m_current_table.clear();
    m_current_symbols.clear();
    m_current_fields.clear();
}

void line_sender_buffer::finalize_pending_row() {
    if (m_has_row_in_progress) {
        commit_row(std::nullopt);
    }
}

void line_sender_buffer::clear() {
    m_buffer.clear();
    m_has_row_in_progress = false;
    m_current_table.clear();
    m_current_symbols.clear();
    m_current_fields.clear();
}

bool line_sender_buffer::empty() const {
    return m_buffer.empty() && !m_has_row_in_progress;
}

std::size_t line_sender_buffer::size() const {
    return m_buffer.size();
}

const std::string& line_sender_buffer::get_data() const {
    return m_buffer;
}

// =====================================================================
// line_sender implementation
// =====================================================================

line_sender line_sender::from_conf(std::string_view conf) {
    // Parse conf strings such as:
    // "tcp::addr=127.0.0.1:9009"
    // "addr=127.0.0.1:9009;"
    // "127.0.0.1:9009"
    // "127.0.0.1"
    std::string_view str = conf;

    // Look for addr= key
    auto addr_pos = str.find("addr=");
    if (addr_pos != std::string_view::npos) {
        str = str.substr(addr_pos + 5);
    } else {
        // Strip tcp:: prefix if present
        if (str.rfind("tcp::", 0) == 0) {
            str = str.substr(5);
        }
    }

    // Cut off any following options separated by ';'
    auto semi_pos = str.find(';');
    if (semi_pos != std::string_view::npos) {
        str = str.substr(0, semi_pos);
    }

    // Split host and port
    auto colon_pos = str.rfind(':');
    std::string host;
    uint16_t port = 9009;

    if (colon_pos != std::string_view::npos) {
        host = std::string(str.substr(0, colon_pos));
        std::string port_str(str.substr(colon_pos + 1));
        if (!port_str.empty()) {
            port = static_cast<uint16_t>(std::stoi(port_str));
        }
    } else {
        host = std::string(str);
    }

    if (host.empty()) {
        throw std::invalid_argument("QuestDB line_sender: host address cannot be empty in config");
    }

    return line_sender(std::move(host), port);
}

line_sender::line_sender(std::string host, uint16_t port)
    : m_host(std::move(host)), m_port(port) {
    connect_socket();
}

line_sender::~line_sender() {
    close();
}

line_sender::line_sender(line_sender&& other) noexcept
    : m_host(std::move(other.m_host)),
      m_port(other.m_port),
      m_sockfd(other.m_sockfd) {
    other.m_sockfd = -1;
}

line_sender& line_sender::operator=(line_sender&& other) noexcept {
    if (this != &other) {
        close();
        m_host = std::move(other.m_host);
        m_port = other.m_port;
        m_sockfd = other.m_sockfd;
        other.m_sockfd = -1;
    }
    return *this;
}

line_sender_buffer line_sender::new_buffer() const {
    return line_sender_buffer();
}

void line_sender::connect_socket() {
    close();

    struct addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    std::string port_str = std::to_string(m_port);
    struct addrinfo* res = nullptr;

    int rc = getaddrinfo(m_host.c_str(), port_str.c_str(), &hints, &res);
    if (rc != 0 || res == nullptr) {
        throw std::runtime_error("QuestDB line_sender: failed to resolve host '" + m_host + "': " + gai_strerror(rc));
    }

    int sock = -1;
    for (struct addrinfo* p = res; p != nullptr; p = p->ai_next) {
        sock = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sock < 0) continue;

        // Set TCP_NODELAY to avoid buffering delay
        int flag = 1;
        setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));

        // Enable SO_KEEPALIVE
        setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &flag, sizeof(flag));

        // Set send timeout to 5 seconds
        struct timeval tv{};
        tv.tv_sec = 5;
        tv.tv_usec = 0;
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        if (::connect(sock, p->ai_addr, p->ai_addrlen) == 0) {
            break; // Successfully connected
        }

        ::close(sock);
        sock = -1;
    }

    freeaddrinfo(res);

    if (sock < 0) {
        throw std::runtime_error("QuestDB line_sender: failed to connect to " + m_host + ":" + std::to_string(m_port) + " (" + std::strerror(errno) + ")");
    }

    m_sockfd = sock;
}

void line_sender::flush(line_sender_buffer& buffer) {
    buffer.finalize_pending_row();
    if (buffer.empty()) {
        return;
    }

    const std::string& data = buffer.get_data();
    if (data.empty()) {
        buffer.clear();
        return;
    }

    if (m_sockfd < 0) {
        connect_socket();
    }

    size_t total_sent = 0;
    while (total_sent < data.size()) {
        ssize_t n = ::send(m_sockfd, data.data() + total_sent, data.size() - total_sent, MSG_NOSIGNAL);
        if (n <= 0) {
            // Socket disconnected - try reconnecting once
            try {
                connect_socket();
                n = ::send(m_sockfd, data.data() + total_sent, data.size() - total_sent, MSG_NOSIGNAL);
            } catch (...) {
                close();
                throw;
            }

            if (n <= 0) {
                close();
                throw std::runtime_error("QuestDB line_sender: failed to send data over socket: " + std::string(std::strerror(errno)));
            }
        }
        total_sent += static_cast<size_t>(n);
    }

    buffer.clear();
}

void line_sender::flush() {
    // No-op for standalone line_sender without internal buffer
}

bool line_sender::is_connected() const {
    return m_sockfd >= 0;
}

void line_sender::close() {
    if (m_sockfd >= 0) {
        ::close(m_sockfd);
        m_sockfd = -1;
    }
}

} // namespace ingress
} // namespace questdb


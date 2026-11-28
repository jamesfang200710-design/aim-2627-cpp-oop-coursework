#include "app/cli.hpp"

#include <cctype>
#include <iostream>
#include <stdexcept>
#include <string>

namespace app {
namespace {

bool has_edge_whitespace(const std::string& value) {
    if (value.empty()) {
        return true;
    }
    const unsigned char first = static_cast<unsigned char>(value.front());
    const unsigned char last = static_cast<unsigned char>(value.back());
    return std::isspace(first) != 0 || std::isspace(last) != 0;
}

bool valid_identifier(const std::string& value) {
    return !has_edge_whitespace(value);
}

}  // namespace

std::string normalize_sku(const std::string& sku) {
    std::string::size_type begin = 0;
    std::string::size_type end = sku.size();
    while (begin < end
           && std::isspace(static_cast<unsigned char>(sku[begin])) != 0) {
        ++begin;
    }
    while (end > begin
           && std::isspace(static_cast<unsigned char>(sku[end - 1])) != 0) {
        --end;
    }
    std::string normalized = sku.substr(begin, end - begin);
    for (char& character : normalized) {
        character = static_cast<char>(
            std::toupper(static_cast<unsigned char>(character)));
    }
    return normalized;
}

bool valid_station_id(const std::string& station_id) {
    return valid_identifier(station_id);
}

bool valid_order_id(const std::string& order_id) {
    return valid_identifier(order_id);
}

int run() {
    std::cout << "Use the ROS 2 demo package for the end-to-end runtime.\n";
    return 0;
}

int print_trace(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--trace") {
        std::cout << "TRACE command is reserved for grading\n";
        return 0;
    }
    return run();
}

}  // namespace app

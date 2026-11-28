#include "warehouse/domain.hpp"

#include <cctype>
#include <stdexcept>

namespace warehouse {
namespace {

bool has_edge_whitespace(const std::string& value) {
    if (value.empty()) {
        return true;
    }
    const unsigned char first = static_cast<unsigned char>(value.front());
    const unsigned char last = static_cast<unsigned char>(value.back());
    return std::isspace(first) != 0 || std::isspace(last) != 0;
}

}  // namespace

void Inventory::add_station(const std::string& station_id, int stock) {
    if (has_edge_whitespace(station_id)) {
        throw std::invalid_argument("invalid station id");
    }
    if (stock < 0) {
        throw std::invalid_argument("stock must be non-negative");
    }
    if (stations_.find(station_id) != stations_.end()) {
        throw std::invalid_argument("station already registered");
    }
    stations_.emplace(station_id,
                      PickStation{station_id, stock, RobotState::idle, ""});
}

std::optional<PickStation> Inventory::station(
    const std::string& station_id) const {
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<PickStation> Inventory::stations() const {
    std::vector<PickStation> result;
    result.reserve(stations_.size());
    for (const auto& entry : stations_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<PickStation> Inventory::available_for(const Order& order) const {
    std::vector<PickStation> result;
    for (const auto& entry : stations_) {
        const PickStation& pick_station = entry.second;
        if (pick_station.robot_state == RobotState::idle
                && pick_station.stock >= order.quantity) {
            result.push_back(pick_station);
        }
    }
    return result;
}

bool Inventory::reserve(const Order& order, const std::string& station_id) {
    if (order.quantity <= 0 || has_edge_whitespace(order.id)
            || has_edge_whitespace(order.sku)) {
        return false;
    }
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return false;
    }
    PickStation& pick_station = found->second;
    if (pick_station.robot_state != RobotState::idle) {
        return false;
    }
    if (pick_station.stock < order.quantity) {
        return false;
    }
    pick_station.stock -= order.quantity;
    pick_station.robot_state = RobotState::busy;
    pick_station.current_order_id = order.id;
    return true;
}

bool Inventory::finish(const std::string& station_id,
                       const std::string& order_id) {
    const auto found = stations_.find(station_id);
    if (found == stations_.end()) {
        return false;
    }
    PickStation& pick_station = found->second;
    if (pick_station.robot_state != RobotState::busy) {
        return false;
    }
    if (pick_station.current_order_id != order_id) {
        return false;
    }
    pick_station.robot_state = RobotState::idle;
    pick_station.current_order_id.clear();
    return true;
}

}  // namespace warehouse

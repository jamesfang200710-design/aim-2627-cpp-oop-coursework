#include "dispatch/scheduler.hpp"

#include <cctype>
#include <stdexcept>

namespace dispatch {
namespace {

bool has_edge_whitespace(const std::string& value) {
    if (value.empty()) {
        return true;
    }
    const unsigned char first = static_cast<unsigned char>(value.front());
    const unsigned char last = static_cast<unsigned char>(value.back());
    return std::isspace(first) != 0 || std::isspace(last) != 0;
}

bool valid_order(const warehouse::Order& order) {
    if (order.quantity <= 0) {
        return false;
    }
    return !has_edge_whitespace(order.id) && !has_edge_whitespace(order.sku);
}

DispatchDecision reject(const warehouse::Order& order,
                        const std::string& reason) {
    return DispatchDecision{false, order.id, "", reason};
}

}  // namespace

Scheduler::Scheduler(warehouse::Inventory& inventory,
                     std::unique_ptr<DispatchPolicy> policy,
                     audit::Trace& trace)
    : inventory_(inventory), policy_(std::move(policy)), trace_(trace) {
    if (!policy_) {
        throw std::invalid_argument("dispatch policy cannot be null");
    }
}

DispatchDecision Scheduler::submit(const warehouse::Order& order) {
    if (!valid_order(order)) {
        return reject(order, "invalid order");
    }
    const std::vector<warehouse::PickStation> candidates =
        inventory_.available_for(order);
    if (candidates.empty()) {
        return reject(order, "no available station");
    }
    const std::optional<std::string> selected = policy_->select(order,
                                                               candidates);
    if (!selected.has_value()) {
        return reject(order, "no station selected");
    }
    if (!inventory_.reserve(order, *selected)) {
        return reject(order, "reservation failed");
    }
    trace_.append("DISPATCH " + order.id + " " + *selected);
    return DispatchDecision{true, order.id, *selected, "accepted"};
}

std::vector<DispatchDecision> Scheduler::submit_all(
    const std::vector<warehouse::Order>& orders) {
    std::vector<DispatchDecision> results;
    results.reserve(orders.size());
    for (const warehouse::Order& order : orders) {
        results.push_back(submit(order));
    }
    return results;
}

bool Scheduler::complete(const std::string& station_id,
                         const std::string& order_id,
                         std::string& failure_reason) {
    if (!inventory_.finish(station_id, order_id)) {
        failure_reason = "station is not busy with the requested order";
        return false;
    }
    trace_.append("COMPLETE " + order_id + " " + station_id);
    failure_reason.clear();
    return true;
}

const warehouse::Inventory& Scheduler::inventory() const {
    return inventory_;
}

const audit::Trace& Scheduler::trace() const {
    return trace_;
}

}  // namespace dispatch

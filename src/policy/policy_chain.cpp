// src/policy/policy_chain.cpp — YOU IMPLEMENT. Spec §5.3.

#include "policy/policy_chain.h"

#include <optional>
#include <utility>

bool PolicyChain::add(std::unique_ptr<Policy> child) {
    if (child == nullptr) {
        return false;
    }
    children_.push_back(std::move(child));
    return true;
}

std::size_t PolicyChain::size() const noexcept { return children_.size(); }

Decision PolicyChain::evaluate(const CommandRequest& req) {
    if (children_.empty()) {
        return Decision::deny("empty policy chain denies by default", name());
    }

    std::optional<Decision> first_ask;
    for (const auto& child : children_) {
        Decision d = child->evaluate(req);
        if (d.kind == Decision::Kind::Deny) {
            return d;
        }
        if (d.kind == Decision::Kind::Ask && !first_ask.has_value()) {
            first_ask = std::move(d);
        }
    }

    if (first_ask.has_value()) {
        return std::move(*first_ask);
    }

    return Decision::allow("allowed by all policies in chain", name());
}
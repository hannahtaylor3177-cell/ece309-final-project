// src/memory/context_builder.cpp — YOU IMPLEMENT. Spec §4.4.

#include "memory/context_builder.h"
#include "util/min_heap.h"

#include <utility>
#include <vector>

 // TODO: total the tokens; if they fit, keep everything. Otherwise push
    // every unprotected item onto a MinHeap keyed on (drop_rank(role), index)
    // and pop/drop until the total fits or the heap is empty.
    //
    // Clues:
    //  * Heap entries:  MinHeap<std::pair<int, std::size_t>> heap;
    //    std::pair compares .first, then .second, which is exactly
    //    "lowest rank first, then oldest first".
    //  * "The last keep_recent items" start at index items.size() - keep_recent,
    //    but these are unsigned: if keep_recent > items.size() that
    //    subtraction wraps around to a huge number. Handle that case first.
    //  * A vector<bool> keep(items.size(), true) makes the final pass easy:
    //    collect the indices still marked true, in ascending order.
    //  * total_tokens is the sum of the KEPT items; over_budget is
    //    total_tokens > budget.

ContextPlan select_context(const std::vector<ContextItem>& items,
                           std::size_t budget, std::size_t keep_recent) {
    ContextPlan plan;
    const std::size_t n = items.size();

    std::size_t total = 0;
    for (const auto& item : items) {
        total += item.tokens;
    }

    // If everything already fits within budget, keep all indices in order.
    if (total <= budget) {
        plan.keep.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            plan.keep.push_back(i);
        }
        plan.total_tokens = total;
        plan.over_budget = false;
        return plan;
    }

    // Determine the start index of the protected recent window safely without
    // unsigned underflow when keep_recent >= n.
    const std::size_t recent_start = (keep_recent >= n) ? 0 : (n - keep_recent);

    MinHeap<std::pair<int, std::size_t>> heap;
    for (std::size_t i = 0; i < recent_start; ++i) {
        const auto& item = items[i];
        if (item.role == Role::System || item.pinned) {
            continue;
        }
        heap.push({drop_rank(item.role), i});
    }

    std::vector<bool> keep(n, true);
    while (total > budget && !heap.empty()) {
        const auto [rank, idx] = heap.pop();
        (void)rank;
        keep[idx] = false;
        total -= items[idx].tokens;
    }

    for (std::size_t i = 0; i < n; ++i) {
        if (keep[i]) {
            plan.keep.push_back(i);
        }
    }
    plan.total_tokens = total;
    plan.over_budget = (total > budget);
    return plan;
}

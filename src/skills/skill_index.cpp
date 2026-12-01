// src/skills/skill_index.cpp — YOU IMPLEMENT. Spec §6.3.

#include "skills/skill_index.h"
#include "util/min_heap.h"
#include "util/text.h"
#include <utility>
#include <vector>

void SkillIndex::add(std::size_t doc_id, std::string_view text) {
    const auto tokens = unique_tokens(text);
    for (const auto& word : tokens) {
        postings_[word].push_back(doc_id);
    }
}

const std::vector<std::size_t>* SkillIndex::postings(std::string_view word) const {
    auto it = postings_.find(std::string(word));
    if (it == postings_.end()) {
        return nullptr;
    }
    return &it->second;
}

std::size_t SkillIndex::word_count() const noexcept {
    return postings_.size();
}

std::vector<std::size_t> SkillIndex::search(std::string_view query, std::size_t k) const {
    if (k == 0 || query.empty()) {
        return {};
    }

    const auto query_words = unique_tokens(query);
    if (query_words.empty()) {
        return {};
    }

    std::unordered_map<std::size_t, std::size_t> scores;
    for (const auto& word : query_words) {
        auto it = postings_.find(word);
        if (it == postings_.end()) {
            continue;
        }
        for (std::size_t doc_id : it->second) {
            ++scores[doc_id];
        }
    }

    if (scores.empty()) {
        return {};
    }

    using Entry = std::pair<std::size_t, std::size_t>;  // (score, doc_id)
    std::vector<Entry> candidates;
    candidates.reserve(scores.size());
    for (const auto& [doc_id, score] : scores) {
        candidates.emplace_back(score, doc_id);
    }

    // Comparator: true when `a` is WORSE than `b`
    // (lower score is worse; on equal score, larger doc_id is worse)
    auto worse = [](const Entry& a, const Entry& b) {
        if (a.first != b.first) {
            return a.first < b.first;
        }
        return a.second > b.second;
    };

    std::vector<Entry> best = top_k(candidates, k, worse);
    std::vector<std::size_t> result;
    result.reserve(best.size());
    for (const auto& [score, doc_id] : best) {
        (void)score;
        result.push_back(doc_id);
    }
    return result;
}
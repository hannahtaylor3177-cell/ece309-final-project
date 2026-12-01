// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <numeric>
#include <random>
#include <stdexcept>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================

// 9 (heap): empty exceptions, top_k edge cases (k=0, k>n), and 100k timing.
TEST(heap_empty_and_top_k_benchmark) {
    MinHeap<int> empty_h;
    bool threw_top = false;
    try { (void)empty_h.top(); } catch (const std::out_of_range&) { threw_top = true; }
    CHECK(threw_top);

    bool threw_pop = false;
    try { (void)empty_h.pop(); } catch (const std::out_of_range&) { threw_pop = true; }
    CHECK(threw_pop);

    std::vector<int> small{5, 1, 9, 3, 7};
    CHECK_EQ(top_k(small, 0), (std::vector<int>{}));
    CHECK_EQ(top_k(small, 10), (std::vector<int>{9, 7, 5, 3, 1}));

    // 100,000 random numbers benchmark (k = 10 vs std::sort)
    std::mt19937 rng(42);
    std::vector<int> data(100000);
    for (int& v : data) v = static_cast<int>(rng());

    auto t0 = std::chrono::steady_clock::now();
    std::vector<int> tk = top_k(data, 10);
    auto t1 = std::chrono::steady_clock::now();

    std::vector<int> sorted = data;
    auto t2 = std::chrono::steady_clock::now();
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());
    auto t3 = std::chrono::steady_clock::now();

    sorted.resize(10);
    CHECK_EQ(tk, sorted);

    double ms_topk = std::chrono::duration<double, std::milli>(t1 - t0).count();
    double ms_sort = std::chrono::duration<double, std::milli>(t3 - t2).count();
    std::printf("  [bench heap] n=100000, k=10: top_k = %.3f ms, std::sort = %.3f ms\n",
                ms_topk, ms_sort);
}

// 10 (lru): capacity 0 & 1, put update-in-place, and hit/miss/eviction stats.
TEST(lru_capacity_and_stats) {
    LruCache<std::string, int> c0(0);
    c0.put("a", 1);
    CHECK_EQ(c0.size(), std::size_t{0});
    CHECK(c0.get("a") == nullptr);
    CHECK_EQ(c0.stats().misses, std::size_t{1});
    CHECK_EQ(c0.stats().evictions, std::size_t{0});

    LruCache<std::string, int> c1(1);
    c1.put("x", 10);
    c1.put("x", 20);  // update in place: no eviction, no hit/miss
    CHECK_EQ(c1.size(), std::size_t{1});
    CHECK_EQ(c1.stats().evictions, std::size_t{0});
    const int* v = c1.get("x");
    REQUIRE(v != nullptr);
    CHECK_EQ(*v, 20);
    CHECK_EQ(c1.stats().hits, std::size_t{1});

    c1.put("y", 30);  // evicts "x"
    CHECK(!c1.contains("x"));
    CHECK_EQ(c1.stats().evictions, std::size_t{1});
}

// 11 (lru): erase head, middle, and tail, verifying keys_mru_to_lru() after each.
TEST(lru_erase_head_middle_tail) {
    LruCache<std::string, int> c(4);
    c.put("a", 1);
    c.put("b", 2);
    c.put("c", 3);
    c.put("d", 4);  // MRU -> LRU: d, c, b, a
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"d", "c", "b", "a"}));

    CHECK(!c.erase("missing"));
    CHECK(c.erase("d"));  // erase head
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "b", "a"}));

    CHECK(c.erase("b"));  // erase middle
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));

    CHECK(c.erase("a"));  // erase tail
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c"}));
    CHECK_EQ(c.size(), std::size_t{1});
}

// 12 (bst): leaf, one-child, and root removal, plus duplicate rejection and hand-drawn height.
TEST(bst_remove_cases_and_height) {
    MemoryIndex t;
    CHECK_EQ(t.height(), std::size_t{0});
    // Shape: root 10 -> left 5 (right 7), right 15 -> height = 3
    for (std::uint64_t id : {10, 5, 15, 7}) {
        REQUIRE(t.insert(MemoryRecord{id, "v"}));
    }
    CHECK(!t.insert(MemoryRecord{10, "dup"}));  // duplicate rejected
    CHECK_EQ(t.size(), std::size_t{4});
    CHECK_EQ(t.height(), std::size_t{3});

    REQUIRE(t.remove(15));  // leaf
    CHECK_EQ(t.size(), std::size_t{3});
    REQUIRE(t.remove(5));   // one child (7 replaces 5)
    CHECK_EQ(t.size(), std::size_t{2});
    REQUIRE(t.remove(10));  // root removal
    CHECK_EQ(t.size(), std::size_t{1});
    REQUIRE(t.find(7) != nullptr);
    CHECK_EQ(t.height(), std::size_t{1});
}

// 13 (bst): AVL height check on 1,000 sequential vs shuffled inserts (plus removals).
TEST(bst_sequential_vs_shuffled_height) {
    MemoryIndex seq;
    for (std::uint64_t id = 1; id <= 1000; ++id) {
        REQUIRE(seq.insert(MemoryRecord{id, "m"}));
    }
    CHECK(seq.height() <= 14u);  // AVL upper bound for n=1000 is 14 (actual: 10)

    std::vector<std::uint64_t> ids(1000);
    std::iota(ids.begin(), ids.end(), 1);
    std::mt19937 rng(123);
    std::shuffle(ids.begin(), ids.end(), rng);

    MemoryIndex shuf;
    for (std::uint64_t id : ids) {
        REQUIRE(shuf.insert(MemoryRecord{id, "m"}));
    }
    CHECK(shuf.height() <= 14u);

    // Delete half the sequential tree and confirm height stays logarithmic
    for (std::uint64_t id = 1; id <= 500; ++id) {
        REQUIRE(seq.remove(id));
    }
    CHECK_EQ(seq.size(), std::size_t{500});
    CHECK(seq.height() <= 13u);

    std::printf("  [bench avl] 1000 nodes: sequential height = %zu, shuffled height = %zu (post-500-delete = %zu)\n",
                seq.height(), shuf.height(), seq.height());
}

// 14 (ctx): pinned/system/recent items survive even when over_budget is true.
TEST(ctx_protected_and_over_budget) {
    std::vector<ContextItem> items{
        {Role::System, 30, false},     // 0: protected (System)
        {Role::User, 20, true},        // 1: protected (pinned)
        {Role::Tool, 15, false},       // 2: dropped 1st
        {Role::User, 15, false},       // 3: dropped 2nd
        {Role::Assistant, 25, false}}; // 4: protected (keep_recent = 1)

    // Drop unprotected items 2 and 3; remaining protected items sum to 75 > 60
    ContextPlan p = select_context(items, 60, 1);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4}));
    CHECK_EQ(p.total_tokens, std::size_t{75});
    CHECK(p.over_budget);
}

// 15 (pol): AllowlistPolicy, ArgumentPatternPolicy, and ConfirmPolicy decisions.
TEST(pol_individual_policies) {
    AllowlistPolicy allow({"ls", "git"});
    CommandRequest r1{"ls", {"-la"}, "1"};
    CommandRequest r2{"rm", {"-rf"}, "2"};
    CHECK(allow.evaluate(r1).kind == Decision::Kind::Allow);
    CHECK(allow.evaluate(r2).kind == Decision::Kind::Deny);

    ArgumentPatternPolicy pat({";", "rm -rf", ""});
    CommandRequest r3{"cat", {"a.txt;", "echo", "hi"}, "3"};
    CHECK(pat.evaluate(r1).kind == Decision::Kind::Allow);
    CHECK(pat.evaluate(r3).kind == Decision::Kind::Deny);
    CHECK(pat.evaluate(r2).kind == Decision::Kind::Deny);

    ConfirmPolicy conf({"git"});
    CommandRequest r4{"git", {"status"}, "4"};
    CHECK(conf.evaluate(r1).kind == Decision::Kind::Allow);
    CHECK(conf.evaluate(r4).kind == Decision::Kind::Ask);
}

// 16 (pol): empty chain denies by default and nested chains preserve leaf policy name.
TEST(pol_nested_and_empty_chain) {
    PolicyChain empty_chain;
    CommandRequest req{"ls", {}, "1"};
    Decision d0 = empty_chain.evaluate(req);
    CHECK(d0.kind == Decision::Kind::Deny);
    CHECK_EQ(d0.policy, std::string("chain"));

    auto inner = std::make_unique<PolicyChain>();
    REQUIRE(!inner->add(nullptr));
    REQUIRE(inner->add(std::make_unique<AllowlistPolicy>(std::vector<std::string>{"ls"})));

    PolicyChain outer;
    REQUIRE(outer.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(outer.add(std::move(inner)));

    CommandRequest bad{"curl", {"example.com"}, "2"};
    Decision d1 = outer.evaluate(bad);
    CHECK(d1.kind == Decision::Kind::Deny);
    CHECK_EQ(d1.policy, std::string("allowlist"));
}

// 17 (graph): chain, self-loop, 3-node cycle, and missing requirement exact errors.
TEST(graph_chain_cycles_and_missing) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "self"}) g.add_node(n);
    g.add_edge("a", "b");
    g.add_edge("b", "c");
    std::vector<std::string> order;
    std::string err;
    REQUIRE(g.order_from("a", &order, &err));
    CHECK_EQ(order, (std::vector<std::string>{"c", "b", "a"}));

    g.add_edge("self", "self");
    CHECK(!g.order_from("self", &order, &err));
    CHECK_EQ(err, std::string("cycle: self -> self"));

    g.add_edge("c", "a");
    CHECK(!g.order_from("a", &order, &err));
    CHECK_EQ(err, std::string("cycle: a -> b -> c -> a"));

    g.add_edge("b", "gone");
    DepGraph g2;
    g2.add_node("a");
    g2.add_node("b");
    g2.add_edge("a", "b");
    g2.add_edge("b", "gone");
    CHECK(!g2.order_from("a", &order, &err));
    CHECK_EQ(err, std::string("missing: gone (required by b)"));
}

// 18 (graph): BFS dependents ordered by (distance, name), handling cycles and missing nodes.
TEST(graph_dependents_bfs_order) {
    DepGraph g;
    for (const char* n : {"base", "mid_b", "mid_a", "top"}) g.add_node(n);
    g.add_edge("mid_b", "base");
    g.add_edge("mid_a", "base");
    g.add_edge("top", "mid_b");
    g.add_edge("base", "top");  // cycle back to base must not include base or loop infinitely

    CHECK_EQ(g.dependents("base"), (std::vector<std::string>{"mid_a", "mid_b", "top"}));

    g.add_edge("top", "ghost");  // ghost is not a node, and base/mid_a/mid_b transitively require top
    CHECK_EQ(g.dependents("ghost"), (std::vector<std::string>{"top", "base", "mid_a", "mid_b"}));
}

// 19 (index): duplicate words in a document post only once; empty/missing queries return empty.
TEST(index_duplicate_terms_and_empty) {
    SkillIndex ix;
    ix.add(0, "csv csv CSV report");
    ix.add(1, "csv table");
    REQUIRE(ix.postings("csv") != nullptr);
    CHECK_EQ(*ix.postings("csv"), (std::vector<std::size_t>{0, 1}));
    CHECK_EQ(ix.word_count(), std::size_t{3});
    CHECK_EQ(ix.search("", 5), (std::vector<std::size_t>{}));
    CHECK_EQ(ix.search("nonexistent", 5), (std::vector<std::size_t>{}));
    CHECK_EQ(ix.search("csv", 0), (std::vector<std::size_t>{}));
}

// 20 (index): timing comparison of SkillIndex::search vs linear_search at 100 / 1,000 / 5,000 docs.
TEST(index_scaling_benchmark) {
    const std::vector<std::string> vocab{
        "alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta",
        "csv", "report", "table", "format", "number", "git", "build", "test",
        "memory", "cache", "graph", "search", "policy", "audit", "skill", "index"};

    for (std::size_t n_docs : {100u, 1000u, 5000u}) {
        std::mt19937 rng(99 + static_cast<unsigned>(n_docs));
        std::vector<std::string> docs(n_docs);
        SkillIndex ix;

        for (std::size_t i = 0; i < n_docs; ++i) {
            std::string doc;
            for (int w = 0; w < 12; ++w) {
                if (w > 0) doc += ' ';
                doc += vocab[rng() % vocab.size()];
            }
            docs[i] = doc;
            ix.add(i, doc);
        }

        const std::string query = "csv report table";
        constexpr int kQueries = 50;

        auto t0 = std::chrono::steady_clock::now();
        std::vector<std::size_t> res_ix;
        for (int q = 0; q < kQueries; ++q) res_ix = ix.search(query, 5);
        auto t1 = std::chrono::steady_clock::now();

        auto t2 = std::chrono::steady_clock::now();
        std::vector<std::size_t> res_lin;
        for (int q = 0; q < kQueries; ++q) res_lin = linear_search(docs, query, 5);
        auto t3 = std::chrono::steady_clock::now();

        CHECK_EQ(res_ix, res_lin);

        double us_ix = std::chrono::duration<double, std::micro>(t1 - t0).count() / kQueries;
        double us_lin = std::chrono::duration<double, std::micro>(t3 - t2).count() / kQueries;
        std::printf("  [bench index] n=%4zu: inverted = %7.2f us/query, linear = %8.2f us/query\n",
                    n_docs, us_ix, us_lin);
    }
}


int main(int argc, char** argv) { return mt::run_all(argc, argv); }

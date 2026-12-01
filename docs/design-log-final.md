# Final Project Design Log
**Author:** <your name> · **P2 code used:** <instructor reference> · **P3 code used:** <instructor reference>
**Tools used:** Course content, including lecture slides and provided lecture notes, Google (including cppreference.com) for C++ standard library documentation and troubleshooting compiler warnings, and peer/mentor code review (consulting a Computer Engineering graduate for high-level debugging and architectural feedback).


## 1. LRU cache: why get and put are O(1)
To guarantee $O(1)$ worst-case lookup, insertion, and eviction without relying on `std::list`, I paired an `std::unordered_map<K, Node*>` with a hand-written doubly linked list bounded by sentinel `head_` (MRU) and `tail_` (LRU) dummy nodes. Using sentinels eliminates null-pointer branches at the boundaries so every list splice executes a fixed number of assignments.

**(a) Pointer changes during a `get()` hit on a middle node `n`:**
1. Detach `n` from its neighbors: `n->prev->next = n->next` and `n->next->prev = n->prev`.
2. Re-link `n` immediately after `head_` : `n->prev = head_`, `n->next = head_->next`, `head_->next->prev = n`, and `head_->next = n`.

**(b) Pointer changes during a `put()` of a new key at capacity (evicting `victim = tail_->prev`):**
1. Detach `victim` from the back of the list : `victim->prev->next = tail_` and `tail_->prev = victim->prev`. (Its key is also erased from the hash map and `delete victim` frees the node.)
2. Allocate `n` and insert it immediately after `head_` : `n->prev = head_`, `n->next = head_->next`, `head_->next->prev = n`, and `head_->next = n`.

Because hash-table lookup/insertion/erase run in $O(1)$ expected time and every list manipulation performs at most six pointer writes regardless of cache size $N$, both `get()` and `put()` are $O(1)$.

## 2. Heap and top_k
To find the best $k$ items out of $n$ without paying the $O(n \log n)$ cost of sorting the entire input, `top_k` maintains a fixed-size `MinHeap` of at most $k$ elements where the root holds the worst element currently in the top $k$. When $k \ge n$, it pushes all $n$ elements and pops them in sorted order in $O(n \log n)$. When $k < n$, it seeds the heap with the first $k$ items in $O(k \log k)$ time, then scans the remaining $n - k$ items: each item is compared in $O(1)$ against `heap.top()`, and only if it beats the current worst item does `top_k` replace the root and run `sift_down` in $O(\log k)$ time. Extracting the final $k$ results takes $O(k \log k)$, giving $O(n \log k)$ overall time and $O(k)$ auxiliary space.

In my benchmark on $n = 100{,}000$ random integers with $k = 10$, `top_k` finished in **10.755 ms** compared to **68.338 ms** for `std::sort`, because $\log_2(10) \approx 3.3$ comparisons per replacement is dramatically smaller than $\log_2(100{,}000) \approx 16.6$ across a full sort.

## 3. BST height
In an unbalanced binary search tree, inserting keys $1 \dots 1000$ in ascending order places every new node as the right child of the previous maximum. Because no left subtrees ever form, the tree turns into a singly linked list of height 1000, whereas inserting the same 1,000 keys in shuffled order yields a near-balanced height of **21** ($\approx 2.1 \log_2 1000$). That degeneration degrades `find()`, `insert()`, and `remove()` from $O(\log n)$ to $O(n)$ worst-case time because searching for key `1000` must traverse all 1,000 pointers.

To fix this permanently, I implemented the AVL self-balancing bonus in `MemoryIndex`. Each `Node` caches its subtree height, and after every recursive insertion or deletion the tree checks `balance_factor(n) = height(left) - height(right)` and applies single (`LL`, `RR`) or double (`LR`, `RL`) rotations whenever $|\text{bf}| > 1$. With AVL balancing enabled, inserting $1 \dots 1000$ sequentially produces a height of **10** ($\lceil \log_2(1001) \rceil$), guaranteeing $O(\log n)$ lookups.

## 4. Three colors in DFS
A simple two-state `visited` boolean cannot distinguish between a node that is *currently active on the recursion stack* (`Gray`) and a node whose entire dependency subgraph has already been completely explored (`Black`). In a directed acyclic graph with shared dependencies , a two-state DFS mistakes a cross / forward edge to an already-finished node for a back-edge cycle.

For example, a 3-node DAG where `a -> b`, `a -> c`, and `b -> c` (`a` requires `b` and `c`; `b` also requires `c`):
1. DFS starts at `a` and visits its first neighbor `b`.
2. From `b`, DFS visits `c`. `c` has no requirements, so `c` finishes and is marked visited. `b` then finishes.
3. Back at `a`, DFS inspects its second neighbor `c`. With only `visited`/`unvisited`, `c` is already marked visited, so the algorithm falsely reports `cycle: a -> c -> a`.

With three colors, `c` is marked `Black` when its recursion frame exits. When `a` later sees `c` is `Black` (not `Gray`), it safely skips `c` and produces the valid load order `[c, b, a]`.

## 5. Inverted index vs. linear scan
Averaged across 50 three-word queries (`"csv report table"`) over synthetic skill corpora of 12 tokens per document:

| documents | index (ms/query) | linear (ms/query) |
|---|---|---|
| 100 | 0.111 | 3.277 |
| 1,000 | 0.898 | 34.583 |
| 5,000 | 4.384 | 165.780 |

Both curves scale linearly with corpus size $N$ here because every document draws from a fixed 24-word vocabulary (making posting-list lengths proportional to $N$), yet the inverted index is consistently **29× to 38× faster** than `linear_search`. `linear_search` must re-tokenize all $N$ raw strings on every query ($O(N \cdot L)$ string allocations and lowercase conversions), whereas `SkillIndex` tokenizes documents once at `add()` time and touches only integer document IDs in the matching posting lists before selecting the top $k$ via `MinHeap`.

## 6. Threat model
The default `PolicyChain` (`AllowlistPolicy` $\rightarrow$ `ArgumentPatternPolicy` $\rightarrow$ `ConfirmPolicy` $\rightarrow$ `RateLimitPolicy`) defends against arbitrary binary execution (blocking shells like `bash` or `curl`), shell metacharacter chaining (`;`, `&&`, `|`, backticks), destructive flag patterns (`rm -rf`), unconfirmed execution of state-mutating commands like `git`, and runaway command loops via sliding-window rate limiting. However, it does **not** inspect file contents, validate script arguments semantically, or sandbox allowed interpreters. Because `python3` is on the allowlist, an agent can run `python3 -c "import os, shutil; shutil.rmtree('...')"` or read/exfiltrate sensitive files without triggering any blocked binary name or shell-operator substring pattern.

## 7. What I would design differently
First, `SkillIndex` currently scores documents by counting how many distinct query words appear in them, which gives common words like `"format"` the same weight as rare, specific keywords. Weighting rarer words higher would make search results much more accurate as the skill library grows. Second, `PolicyChain` only checks the text of a command before running it, so it cannot stop an allowed program like `python3` from reading or deleting files outside the workspace. Running commands inside a restricted directory would close that gap.
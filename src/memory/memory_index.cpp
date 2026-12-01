// src/memory/memory_index.cpp — YOU IMPLEMENT. Spec §4.3.

#include "memory/memory_index.h"

MemoryIndex::~MemoryIndex() {
    clear();
}

bool MemoryIndex::insert(MemoryRecord rec) {
    bool inserted = false;
    root_ = insert_node(root_, std::move(rec), &inserted);
    if (inserted) {
        ++count_;
    }
    return inserted;
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    const Node* curr = root_;
    while (curr != nullptr) {
        if (id == curr->rec.id) {
            return &curr->rec;
        } else if (id < curr->rec.id) {
            curr = curr->left;
        } else {
            curr = curr->right;
        }
    }
    return nullptr;
}

bool MemoryIndex::remove(std::uint64_t id) {
    bool removed = false;
    root_ = remove_node(root_, id, &removed);
    if (removed) {
        --count_;
    }
    return removed;
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height() const {
    return height_of(root_);
}

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    in_order(root_, fn);
}

void MemoryIndex::clear() {
    destroy(root_);
    root_ = nullptr;
    count_ = 0;
}

void MemoryIndex::destroy(Node* n) {
    if (n == nullptr) {
        return;
    }
    std::vector<Node*> stack;
    stack.push_back(n);
    while (!stack.empty()) {
        Node* curr = stack.back();
        stack.pop_back();
        if (curr->left != nullptr) {
            stack.push_back(curr->left);
        }
        if (curr->right != nullptr) {
            stack.push_back(curr->right);
        }
        delete curr;
    }
}

std::size_t MemoryIndex::height_of(const Node* n) noexcept {
    return n == nullptr ? 0 : n->height;
}

int MemoryIndex::balance_factor(const Node* n) noexcept {
    if (n == nullptr) {
        return 0;
    }
    return static_cast<int>(height_of(n->left)) - static_cast<int>(height_of(n->right));
}

void MemoryIndex::update_height(Node* n) noexcept {
    if (n != nullptr) {
        n->height = 1 + std::max(height_of(n->left), height_of(n->right));
    }
}

MemoryIndex::Node* MemoryIndex::rotate_right(Node* y) noexcept {
    Node* x = y->left;
    Node* t2 = x->right;

    x->right = y;
    y->left = t2;

    update_height(y);
    update_height(x);
    return x;
}

MemoryIndex::Node* MemoryIndex::rotate_left(Node* x) noexcept {
    Node* y = x->right;
    Node* t2 = y->left;

    y->left = x;
    x->right = t2;

    update_height(x);
    update_height(y);
    return y;
}

MemoryIndex::Node* MemoryIndex::rebalance(Node* n) noexcept {
    if (n == nullptr) {
        return nullptr;
    }
    update_height(n);
    const int bf = balance_factor(n);

    // Left-heavy
    if (bf > 1) {
        if (balance_factor(n->left) < 0) {
            n->left = rotate_left(n->left);   // Left-Right case
        }
        return rotate_right(n);               // Left-Left case
    }

    // Right-heavy
    if (bf < -1) {
        if (balance_factor(n->right) > 0) {
            n->right = rotate_right(n->right); // Right-Left case
        }
        return rotate_left(n);                 // Right-Right case
    }

    return n;
}

void MemoryIndex::in_order(const Node* n,
                           const std::function<void(const MemoryRecord&)>& fn) {
    std::vector<const Node*> stack;
    const Node* curr = n;
    while (curr != nullptr || !stack.empty()) {
        while (curr != nullptr) {
            stack.push_back(curr);
            curr = curr->left;
        }
        curr = stack.back();
        stack.pop_back();
        fn(curr->rec);
        curr = curr->right;
    }
}

MemoryIndex::Node* MemoryIndex::insert_node(Node* n, MemoryRecord rec, bool* inserted) {
    if (n == nullptr) {
        *inserted = true;
        return new Node{std::move(rec), nullptr, nullptr, 1};
    }

    if (rec.id == n->rec.id) {
        *inserted = false;
        return n;
    } else if (rec.id < n->rec.id) {
        n->left = insert_node(n->left, std::move(rec), inserted);
    } else {
        n->right = insert_node(n->right, std::move(rec), inserted);
    }

    return *inserted ? rebalance(n) : n;
}

MemoryIndex::Node* MemoryIndex::remove_node(Node* n, std::uint64_t id, bool* removed) {
    if (n == nullptr) {
        return nullptr;
    }

    if (id < n->rec.id) {
        n->left = remove_node(n->left, id, removed);
        return *removed ? rebalance(n) : n;
    }
    if (id > n->rec.id) {
        n->right = remove_node(n->right, id, removed);
        return *removed ? rebalance(n) : n;
    }

    // Found target node
    *removed = true;

    // Leaf or one child
    if (n->left == nullptr) {
        Node* right_child = n->right;
        delete n;
        return right_child;
    }
    if (n->right == nullptr) {
        Node* left_child = n->left;
        delete n;
        return left_child;
    }

    // Two children: copy in-order successor and recursively remove it so the
    // path from n->right down to the successor is also rebalanced.
    Node* succ = n->right;
    while (succ->left != nullptr) {
        succ = succ->left;
    }
    n->rec = std::move(succ->rec);
    bool dummy = false;
    n->right = remove_node(n->right, n->rec.id, &dummy);

    return rebalance(n);
}
#pragma once

#include <cstddef>
#include <list>
#include <string>
#include <unordered_map>
#include <utility>

namespace mil {

// Cache LRU limitado por bytes. Os ponteiros devolvidos por Find/Put continuam
// válidos até a próxima chamada de Put (que pode descartar entradas antigas).
template <typename Value>
class LruCache {
public:
    explicit LruCache(std::size_t budgetBytes) : budgetBytes_(budgetBytes) {}

    const Value* Find(const std::string& key) {
        auto it = index_.find(key);
        if (it == index_.end()) {
            return nullptr;
        }
        order_.splice(order_.begin(), order_, it->second);
        return &it->second->value;
    }

    const Value* Put(const std::string& key, Value value, std::size_t bytes) {
        auto existing = index_.find(key);
        if (existing != index_.end()) {
            usedBytes_ -= existing->second->bytes;
            order_.erase(existing->second);
            index_.erase(existing);
        }
        order_.push_front(Node{key, std::move(value), bytes});
        index_[key] = order_.begin();
        usedBytes_ += bytes;
        EvictExceptNewest();
        return &order_.front().value;
    }

    void Erase(const std::string& key) {
        auto it = index_.find(key);
        if (it == index_.end()) {
            return;
        }
        usedBytes_ -= it->second->bytes;
        order_.erase(it->second);
        index_.erase(it);
    }

    void Clear() {
        order_.clear();
        index_.clear();
        usedBytes_ = 0;
    }

    std::size_t UsedBytes() const { return usedBytes_; }
    std::size_t Size() const { return index_.size(); }
    std::size_t BudgetBytes() const { return budgetBytes_; }

private:
    struct Node {
        std::string key;
        Value value;
        std::size_t bytes = 0;
    };

    void EvictExceptNewest() {
        // A entrada recém-inserida nunca é descartada, mesmo se sozinha passar do limite.
        while (usedBytes_ > budgetBytes_ && order_.size() > 1) {
            Node& oldest = order_.back();
            usedBytes_ -= oldest.bytes;
            index_.erase(oldest.key);
            order_.pop_back();
        }
    }

    std::size_t budgetBytes_ = 0;
    std::size_t usedBytes_ = 0;
    std::list<Node> order_;
    std::unordered_map<std::string, typename std::list<Node>::iterator> index_;
};

}  // namespace mil

#pragma once

#include <cassert>
#include <cstddef>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace tensorserve {

class BufferPool {
public:
    // -----------------------------------------------------------------------
    // RAII lease handle. Returned by acquire(). When this object is destroyed
    // (or goes out of scope), the block is automatically returned to the pool.
    // -----------------------------------------------------------------------
    class Buffer {
    public:
        Buffer() = default;

        ~Buffer() {
            if (pool_ && data_.data()) {
                pool_->release(data_.data());
            }
        }

        // Copying is deleted — only one owner at a time
        Buffer(const Buffer&)            = delete;
        Buffer& operator=(const Buffer&) = delete;

        // Moving transfers ownership; the moved-from Buffer becomes invalid
        Buffer(Buffer&& other) noexcept
            : data_(other.data_), pool_(other.pool_) {
            other.pool_ = nullptr;
            other.data_ = {};
        }

        Buffer& operator=(Buffer&& other) noexcept {
            if (this != &other) {
                if (pool_ && data_.data()) pool_->release(data_.data());
                data_       = other.data_;
                pool_       = other.pool_;
                other.pool_ = nullptr;
                other.data_ = {};
            }
            return *this;
        }

        std::span<std::byte> data()  const { return data_; }
        std::size_t          size()  const { return data_.size(); }
        bool                 valid() const { return pool_ != nullptr; }

    private:
        friend class BufferPool;

        Buffer(std::span<std::byte> data, BufferPool* pool)
            : data_(data), pool_(pool) {}

        std::span<std::byte> data_;
        BufferPool*          pool_ = nullptr;
    };

    // -----------------------------------------------------------------------
    // pool construction
    // block_size:  bytes per block (will be rounded up to alignment boundary)
    // block_count: total number of pre-allocated blocks
    // alignment:   must be a power of 2; 64 aligns to a cache line / AVX-512
    // -----------------------------------------------------------------------
    BufferPool(std::size_t block_size,
               std::size_t block_count,
               std::size_t alignment = 64)
        : block_count_(block_count), alignment_(alignment)
    {
        // Round block_size up to the nearest multiple of alignment so that
        // pointer arithmetic (base + i * block_size_) always lands aligned.
        block_size_ = (block_size + alignment - 1) & ~(alignment - 1);

        memory_ = std::aligned_alloc(alignment_, block_size_ * block_count_);
        if (!memory_) throw std::bad_alloc{};

        // Push a pointer to each block onto the free list
        free_list_.reserve(block_count_);
        auto* base = static_cast<std::byte*>(memory_);
        for (std::size_t i = 0; i < block_count_; ++i) {
            free_list_.push_back(base + i * block_size_);
        }
    }

    ~BufferPool() { std::free(memory_); }

    // Pool owns the backing memory — copying or moving it makes no sense
    BufferPool(const BufferPool&)            = delete;
    BufferPool& operator=(const BufferPool&) = delete;

    // -----------------------------------------------------------------------
    // acquire — O(1). Returns nullopt when the pool is exhausted.
    // -----------------------------------------------------------------------
    std::optional<Buffer> acquire() {
        std::lock_guard lock{mutex_};
        if (free_list_.empty()) return std::nullopt;

        void* ptr = free_list_.back();
        free_list_.pop_back();
        return Buffer{
            std::span<std::byte>{static_cast<std::byte*>(ptr), block_size_},
            this
        };
    }

    std::size_t available()   const { std::lock_guard lock{mutex_}; return free_list_.size(); }
    std::size_t block_size()  const { return block_size_; }
    std::size_t block_count() const { return block_count_; }

private:
    void release(void* ptr) {
        std::lock_guard lock{mutex_};
        free_list_.push_back(ptr);
    }

    std::size_t          block_size_;
    std::size_t          block_count_;
    std::size_t          alignment_;
    void*                memory_;
    std::vector<void*>   free_list_;
    mutable std::mutex   mutex_;
};

} // namespace tensorserve

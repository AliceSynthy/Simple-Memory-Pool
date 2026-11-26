#include "memory_pool.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <thread>
#include <unordered_set>
#include <vector>

static void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

static void testPool() {
    check(pool_init(0, 256) == nullptr, "Accepted a zero element size");
    check(pool_init(1, 0) == nullptr, "Accepted a zero block size");
    check(pool_init(1, 1) == nullptr, "Accepted a block too small for a free node");
    check(pool_init(257, 256) == nullptr, "Accepted an element larger than the block");
    constexpr auto maxSize = std::numeric_limits<ull>::max();
    check(pool_init(maxSize, maxSize) == nullptr, "Accepted an overflowing slot size");
    check(pool_malloc(nullptr) == nullptr, "Accepted a null pool");

    const std::size_t alignment = alignof(std::max_align_t);
    MemPool* pool = pool_init(1, alignment);
    check(pool != nullptr, "Failed to create a pool for one-byte elements");
    pool_free(pool, nullptr);

    std::vector<void*> elements(INITBLOCKS + 1);
    std::unordered_set<void*> addresses;
    for (std::size_t i = 0; i < elements.size(); ++i) {
        void* elem = pool_malloc(pool);
        check(elem != nullptr, "Failed to allocate a slot");
        check(reinterpret_cast<std::uintptr_t>(elem) % alignment == 0, "Misaligned slot");
        check(addresses.insert(elem).second, "Returned an address already in use");
        *static_cast<unsigned char*>(elem) = static_cast<unsigned char>(i);
        elements[i] = elem;
    }

    check(pool->usedblock == elements.size() && pool->blockcap > INITBLOCKS,
          "Did not expand the block array");
    for (std::size_t i = 0; i < elements.size(); ++i) {
        check(*static_cast<unsigned char*>(elements[i]) == i, "Expansion corrupted a live slot");
        pool_free(pool, elements[i]);
    }
    for (auto it = elements.rbegin(); it != elements.rend(); ++it) {
        check(pool_malloc(pool) == *it, "Did not reuse freed slots in order");
    }
    pool_destroy(pool);

    const std::size_t elementSize = alignment + 1;
    pool = pool_init(elementSize, 16 * alignment);
    check(pool != nullptr, "Failed to create an oddly sized pool");
    std::atomic<bool> ok{true};
    std::array<std::thread, 4> workers;
    for (std::size_t i = 0; i < workers.size(); ++i) {
        workers[i] = std::thread([pool, elementSize, alignment, i, &ok] {
            for (int round = 0; round < 2000; ++round) {
                std::array<void*, 8> slots{};
                for (void*& slot : slots) {
                    slot = pool_malloc(pool);
                    if (!slot || reinterpret_cast<std::uintptr_t>(slot) % alignment != 0) {
                        ok = false;
                        break;
                    }
                    std::memset(slot, static_cast<int>(i + 1), elementSize);
                }
                for (void* slot : slots) {
                    if (!slot) break;
                    const auto* bytes = static_cast<const unsigned char*>(slot);
                    if (bytes[0] != i + 1 || bytes[elementSize - 1] != i + 1) ok = false;
                    pool_free(pool, slot);
                }
            }
        });
    }
    for (auto& worker : workers) worker.join();
    pool_destroy(pool);
    check(ok, "Concurrent allocation or reuse failed");
}

template <typename Allocate, typename Release>
static double measure(std::size_t batchSize, int rounds, Allocate allocate, Release release) {
    std::vector<void*> elements(batchSize);
    const auto start = std::chrono::steady_clock::now();
    for (int round = 0; round < rounds; ++round) {
        for (void*& element : elements) {
            element = allocate();
            check(element != nullptr, "Allocation failed during benchmark");
        }
        for (void* element : elements) release(element);
    }
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

static void benchmark(std::size_t batchSize, int rounds) {
    MemPool* pool = pool_init();
    check(pool != nullptr, "Failed to create benchmark pool");
    const auto poolTime = measure(batchSize, rounds, [pool] { return pool_malloc(pool); },
                                  [pool](void* elem) { pool_free(pool, elem); });
    pool_destroy(pool);

    const auto systemTime = measure(batchSize, rounds, [] { return std::malloc(ELEMSIZE); },
                                    [](void* elem) { std::free(elem); });
    std::cout << batchSize << " allocations per batch, " << rounds << " batches\n"
              << "  Memory pool  " << poolTime << " s\n"
              << "  malloc/free " << systemTime << " s\n";
}

int main() {
    testPool();
    std::cout << "Memory pool checks passed\n";
    benchmark(100000, 1);
    benchmark(20, 5000);
}

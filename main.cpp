#include "memory_pool.h"

#include <cstring>
#include <iostream>
#include <vector>

int main() {
    // Small blocks make both kinds of expansion visible in a short demo.
    const std::size_t blockSize = 256;
    std::vector<void*> elements(64);
    MemPool* pool = pool_init(ELEMSIZE, blockSize);
    if (!pool) {
        std::cerr << "内存池初始化失败\n";
        return 1;
    }

    std::cout << "每块可容纳 " << pool->blocks[0]->capacity << " 个元素\n";
    std::cout << "初始块数 " << pool->usedblock << "，块数组容量 " << pool->blockcap << '\n';

    for (void*& element : elements) {
        element = pool_malloc(pool);
        if (!element) {
            std::cerr << "分配失败\n";
            pool_destroy(pool);
            return 1;
        }
    }
    std::cout << "批量分配后块数 " << pool->usedblock
              << "，块数组容量 " << pool->blockcap << '\n';

    void* first = elements.front();
    pool_free(pool, first);
    elements.front() = pool_malloc(pool);
    if (elements.front() != first) {
        std::cerr << "空闲地址复用失败\n";
        pool_destroy(pool);
        return 1;
    }

    auto* message = static_cast<char*>(elements.front());
    const char sample[] = "Hello, memory pool!";
    std::memcpy(message, sample, sizeof(sample));
    std::cout << "复用成功，写入内容为 " << message << '\n';

    for (void* element : elements) {
        pool_free(pool, element);
    }
    pool_destroy(pool);
}

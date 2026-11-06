#include "bench.hpp"

#include <atomic>
#ifdef BENCHMARK_MEMORY_TRACKING
#include <cstdlib>
#include <limits>
#include <new>
#endif

namespace {

std::atomic<std::uint64_t> observed_value{0};

#ifdef BENCHMARK_MEMORY_TRACKING

struct alignas(std::max_align_t) AllocationHeader {
    std::size_t size;
    void* allocation;
};

std::atomic<std::size_t> live_bytes{0};
std::atomic<std::size_t> peak_bytes{0};

void record_allocation(std::size_t size) noexcept {
    const std::size_t live = live_bytes.fetch_add(size, std::memory_order_relaxed) + size;
    std::size_t peak = peak_bytes.load(std::memory_order_relaxed);
    while (peak < live &&
           !peak_bytes.compare_exchange_weak(
               peak, live, std::memory_order_relaxed, std::memory_order_relaxed)) {
    }
}

void* allocate(std::size_t requested_size, std::size_t alignment) {
    const std::size_t size = requested_size == 0 ? 1 : requested_size;
    alignment = std::max(alignment, alignof(AllocationHeader));
    if (alignment > std::numeric_limits<std::size_t>::max() - sizeof(AllocationHeader) ||
        size > std::numeric_limits<std::size_t>::max() - sizeof(AllocationHeader) - alignment) {
        throw std::bad_alloc();
    }

    const std::size_t allocation_size = size + sizeof(AllocationHeader) + alignment - 1;
    void* const allocation = std::malloc(allocation_size);
    if (allocation == nullptr) {
        throw std::bad_alloc();
    }

    const auto start = reinterpret_cast<std::uintptr_t>(allocation) + sizeof(AllocationHeader);
    const auto aligned = (start + alignment - 1) & ~(static_cast<std::uintptr_t>(alignment) - 1U);
    auto* const header = reinterpret_cast<AllocationHeader*>(aligned) - 1;
    ::new (static_cast<void*>(header)) AllocationHeader{size, allocation};
    record_allocation(size);
    return reinterpret_cast<void*>(aligned);
}

void deallocate(void* pointer) noexcept {
    if (pointer == nullptr) {
        return;
    }
    auto* const header = reinterpret_cast<AllocationHeader*>(pointer) - 1;
    live_bytes.fetch_sub(header->size, std::memory_order_relaxed);
    void* const allocation = header->allocation;
    header->~AllocationHeader();
    std::free(allocation);
}

#endif

} // namespace

#ifdef BENCHMARK_MEMORY_TRACKING
void* operator new(std::size_t size) {
    return allocate(size, alignof(std::max_align_t));
}

void* operator new[](std::size_t size) {
    return allocate(size, alignof(std::max_align_t));
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return allocate(size, alignof(std::max_align_t));
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return allocate(size, alignof(std::max_align_t));
    } catch (...) {
        return nullptr;
    }
}

void* operator new(std::size_t size, std::align_val_t alignment) {
    return allocate(size, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment) {
    return allocate(size, static_cast<std::size_t>(alignment));
}

void* operator new(std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try {
        return allocate(size, static_cast<std::size_t>(alignment));
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t size, std::align_val_t alignment, const std::nothrow_t&) noexcept {
    try {
        return allocate(size, static_cast<std::size_t>(alignment));
    } catch (...) {
        return nullptr;
    }
}

void operator delete(void* pointer) noexcept { deallocate(pointer); }
void operator delete[](void* pointer) noexcept { deallocate(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { deallocate(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { deallocate(pointer); }
void operator delete(void* pointer, const std::nothrow_t&) noexcept { deallocate(pointer); }
void operator delete[](void* pointer, const std::nothrow_t&) noexcept { deallocate(pointer); }
void operator delete(void* pointer, std::align_val_t) noexcept { deallocate(pointer); }
void operator delete[](void* pointer, std::align_val_t) noexcept { deallocate(pointer); }
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept { deallocate(pointer); }
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept { deallocate(pointer); }
void operator delete(void* pointer, std::align_val_t, const std::nothrow_t&) noexcept {
    deallocate(pointer);
}
void operator delete[](void* pointer, std::align_val_t, const std::nothrow_t&) noexcept {
    deallocate(pointer);
}
#endif

namespace benchmark {

MemorySnapshot memory_snapshot() noexcept {
#ifdef BENCHMARK_MEMORY_TRACKING
    return {
        live_bytes.load(std::memory_order_relaxed),
        peak_bytes.load(std::memory_order_relaxed)
    };
#else
    return {};
#endif
}

void reset_memory_peak() noexcept {
#ifdef BENCHMARK_MEMORY_TRACKING
    peak_bytes.store(live_bytes.load(std::memory_order_relaxed), std::memory_order_relaxed);
#endif
}

void consume(std::uint64_t value) noexcept {
    observed_value.fetch_xor(value, std::memory_order_relaxed);
}

} // namespace benchmark

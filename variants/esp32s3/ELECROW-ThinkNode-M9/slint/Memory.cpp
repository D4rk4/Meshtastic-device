#ifdef M9_SLINT
#include <esp_heap_caps.h>
#include <algorithm>
#include <cstddef>

extern "C" void *m9_alloc(size_t size, size_t alignment)
{
    alignment = std::max(alignment, sizeof(void *));
    return heap_caps_aligned_alloc(alignment, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}

extern "C" void m9_free(void *ptr)
{
    heap_caps_free(ptr);
}
#endif

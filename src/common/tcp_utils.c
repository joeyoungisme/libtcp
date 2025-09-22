#include "tcp_internal.h"
#include "tcp_socket_utils.h"
#include <stdlib.h>
#include <string.h>

/* Placeholder implementations for basic utility functions */

/* This file will contain common utility functions that are shared
 * across the entire library, such as:
 * - Memory allocation helpers
 * - String utilities
 * - Time utilities
 * - Cross-platform compatibility functions
 */

/* Memory allocation with error logging */
void* tcp_malloc(size_t size)
{
    void* ptr = malloc(size);
    if (!ptr && size > 0) {
        TCP_LOG_ERROR("Failed to allocate %zu bytes", size);
    }
    return ptr;
}

void* tcp_calloc(size_t nmemb, size_t size)
{
    void* ptr = calloc(nmemb, size);
    if (!ptr && nmemb > 0 && size > 0) {
        TCP_LOG_ERROR("Failed to allocate %zu * %zu bytes", nmemb, size);
    }
    return ptr;
}

void* tcp_realloc(void* ptr, size_t size)
{
    void* new_ptr = realloc(ptr, size);
    if (!new_ptr && size > 0) {
        TCP_LOG_ERROR("Failed to reallocate to %zu bytes", size);
    }
    return new_ptr;
}

void tcp_free(void* ptr)
{
    free(ptr);
}

/* String duplication with error logging */
char* tcp_strdup(const char* s)
{
    if (!s) {
        return NULL;
    }
    
    size_t len = strlen(s) + 1;
    char* copy = tcp_malloc(len);
    if (copy) {
        memcpy(copy, s, len);
    }
    return copy;
}

/* Get current time in milliseconds */
uint64_t tcp_get_time_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
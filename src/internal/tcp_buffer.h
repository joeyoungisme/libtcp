#ifndef TCP_BUFFER_H
#define TCP_BUFFER_H

#include "tcp_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Create a new circular buffer
 * @param size Buffer size in bytes
 * @return Buffer instance on success, NULL on failure
 */
tcp_buffer_t* tcp_buffer_create(size_t size);

/**
 * Destroy buffer and free resources
 * @param buffer Buffer to destroy
 */
void tcp_buffer_destroy(tcp_buffer_t* buffer);

/**
 * Write data to buffer
 * @param buffer Buffer to write to
 * @param data Data to write
 * @param len Length of data
 * @return Number of bytes actually written
 */
size_t tcp_buffer_write(tcp_buffer_t* buffer, const char* data, size_t len);

/**
 * Read data from buffer
 * @param buffer Buffer to read from
 * @param data Output buffer
 * @param len Maximum bytes to read
 * @return Number of bytes actually read
 */
size_t tcp_buffer_read(tcp_buffer_t* buffer, char* data, size_t len);

/**
 * Peek at data in buffer without consuming it
 * @param buffer Buffer to peek at
 * @param data Output buffer
 * @param len Maximum bytes to peek
 * @return Number of bytes actually peeked
 */
size_t tcp_buffer_peek(tcp_buffer_t* buffer, char* data, size_t len);

/**
 * Consume/discard data from buffer
 * @param buffer Buffer to consume from
 * @param len Number of bytes to consume
 * @return Number of bytes actually consumed
 */
size_t tcp_buffer_consume(tcp_buffer_t* buffer, size_t len);

/**
 * Get number of bytes available for reading
 * @param buffer Buffer to query
 * @return Number of bytes available
 */
size_t tcp_buffer_get_available(tcp_buffer_t* buffer);

/**
 * Get number of bytes available for writing
 * @param buffer Buffer to query
 * @return Number of bytes available for writing
 */
size_t tcp_buffer_get_free_space(tcp_buffer_t* buffer);

/**
 * Check if buffer is empty
 * @param buffer Buffer to check
 * @return True if empty, false otherwise
 */
bool tcp_buffer_is_empty(tcp_buffer_t* buffer);

/**
 * Check if buffer is full
 * @param buffer Buffer to check
 * @return True if full, false otherwise
 */
bool tcp_buffer_is_full(tcp_buffer_t* buffer);

/**
 * Clear all data from buffer
 * @param buffer Buffer to clear
 */
void tcp_buffer_clear(tcp_buffer_t* buffer);

/**
 * Get buffer capacity
 * @param buffer Buffer to query
 * @return Buffer capacity in bytes
 */
size_t tcp_buffer_get_capacity(tcp_buffer_t* buffer);

#ifdef __cplusplus
}
#endif

#endif /* TCP_BUFFER_H */
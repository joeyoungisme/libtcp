#ifndef TCP_THREAD_POOL_H
#define TCP_THREAD_POOL_H

#include "tcp_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Create a new thread pool for handling callbacks
 * @param thread_count Number of worker threads
 * @param queue_size Maximum number of queued events
 * @return Thread pool instance on success, NULL on failure
 */
tcp_thread_pool_t* tcp_thread_pool_create(int thread_count, int queue_size);

/**
 * Destroy thread pool and wait for all threads to finish
 * @param pool Thread pool to destroy
 */
void tcp_thread_pool_destroy(tcp_thread_pool_t* pool);

/**
 * Submit an event to the thread pool for processing
 * @param pool Thread pool
 * @param event Event to process
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_thread_pool_submit(tcp_thread_pool_t* pool, const tcp_event_t* event);

/**
 * Get number of pending events in queue
 * @param pool Thread pool
 * @return Number of pending events, -1 on error
 */
int tcp_thread_pool_get_pending_count(tcp_thread_pool_t* pool);

#ifdef __cplusplus
}
#endif

#endif /* TCP_THREAD_POOL_H */
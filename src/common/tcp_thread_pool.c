#include "tcp_thread_pool.h"
#include "tcp_internal.h"
#include <stdlib.h>
#include <string.h>
#include <errno.h>

/* Event queue structure */
typedef struct {
    tcp_event_t* events;
    int capacity;
    int head;
    int tail;
    int count;
    pthread_mutex_t mutex;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
} tcp_event_queue_t;

/* Thread pool structure */
struct tcp_thread_pool {
    pthread_t* threads;
    int thread_count;
    tcp_event_queue_t* queue;
    volatile bool shutdown;
    pthread_mutex_t shutdown_mutex;
};

/* Worker thread function */
static void* tcp_thread_pool_worker(void* arg);

/* Event queue functions */
static tcp_event_queue_t* tcp_event_queue_create(int capacity);
static void tcp_event_queue_destroy(tcp_event_queue_t* queue);
static tcp_error_code_t tcp_event_queue_push(tcp_event_queue_t* queue, const tcp_event_t* event);
static bool tcp_event_queue_pop(tcp_event_queue_t* queue, tcp_event_t* event, bool wait);

/* Event processing functions */
static void tcp_process_event(const tcp_event_t* event);
static void tcp_free_event_data(tcp_event_t* event);

tcp_thread_pool_t* tcp_thread_pool_create(int thread_count, int queue_size)
{
    if (thread_count <= 0 || queue_size <= 0) {
        TCP_LOG_ERROR("Invalid thread pool parameters: threads=%d, queue_size=%d",
                      thread_count, queue_size);
        return NULL;
    }

    tcp_thread_pool_t* pool = calloc(1, sizeof(tcp_thread_pool_t));
    if (!pool) {
        TCP_LOG_ERROR("Failed to allocate thread pool");
        return NULL;
    }

    /* Create event queue */
    pool->queue = tcp_event_queue_create(queue_size);
    if (!pool->queue) {
        TCP_LOG_ERROR("Failed to create event queue");
        free(pool);
        return NULL;
    }

    /* Initialize thread array */
    pool->threads = calloc(thread_count, sizeof(pthread_t));
    if (!pool->threads) {
        TCP_LOG_ERROR("Failed to allocate thread array");
        tcp_event_queue_destroy(pool->queue);
        free(pool);
        return NULL;
    }

    pool->thread_count = thread_count;
    pool->shutdown = false;

    /* Initialize shutdown mutex */
    if (pthread_mutex_init(&pool->shutdown_mutex, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize shutdown mutex");
        free(pool->threads);
        tcp_event_queue_destroy(pool->queue);
        free(pool);
        return NULL;
    }

    /* Create worker threads */
    for (int i = 0; i < thread_count; i++) {
        if (pthread_create(&pool->threads[i], NULL, tcp_thread_pool_worker, pool) != 0) {
            TCP_LOG_ERROR("Failed to create worker thread %d", i);
            
            /* Signal shutdown and wait for created threads */
            pthread_mutex_lock(&pool->shutdown_mutex);
            pool->shutdown = true;
            pthread_mutex_unlock(&pool->shutdown_mutex);
            
            pthread_cond_broadcast(&pool->queue->not_empty);
            
            for (int j = 0; j < i; j++) {
                pthread_join(pool->threads[j], NULL);
            }
            
            pthread_mutex_destroy(&pool->shutdown_mutex);
            free(pool->threads);
            tcp_event_queue_destroy(pool->queue);
            free(pool);
            return NULL;
        }
    }

    TCP_LOG_INFO("Created thread pool with %d threads, queue size %d", thread_count, queue_size);
    return pool;
}

void tcp_thread_pool_destroy(tcp_thread_pool_t* pool)
{
    if (!pool) {
        return;
    }

    TCP_LOG_INFO("Shutting down thread pool");

    /* Signal shutdown */
    pthread_mutex_lock(&pool->shutdown_mutex);
    pool->shutdown = true;
    pthread_mutex_unlock(&pool->shutdown_mutex);

    /* Wake up all threads */
    pthread_cond_broadcast(&pool->queue->not_empty);

    /* Wait for all threads to finish */
    for (int i = 0; i < pool->thread_count; i++) {
        pthread_join(pool->threads[i], NULL);
    }

    /* Clean up */
    pthread_mutex_destroy(&pool->shutdown_mutex);
    free(pool->threads);
    tcp_event_queue_destroy(pool->queue);
    free(pool);

    TCP_LOG_INFO("Thread pool destroyed");
}

tcp_error_code_t tcp_thread_pool_submit(tcp_thread_pool_t* pool, const tcp_event_t* event)
{
    if (!pool || !event) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&pool->shutdown_mutex);
    if (pool->shutdown) {
        pthread_mutex_unlock(&pool->shutdown_mutex);
        return TCP_ERROR_INVALID_STATE;
    }
    pthread_mutex_unlock(&pool->shutdown_mutex);

    return tcp_event_queue_push(pool->queue, event);
}

int tcp_thread_pool_get_pending_count(tcp_thread_pool_t* pool)
{
    if (!pool) {
        return -1;
    }

    pthread_mutex_lock(&pool->queue->mutex);
    int count = pool->queue->count;
    pthread_mutex_unlock(&pool->queue->mutex);

    return count;
}

/* Worker thread function */
static void* tcp_thread_pool_worker(void* arg)
{
    tcp_thread_pool_t* pool = (tcp_thread_pool_t*)arg;
    tcp_event_t event;

    TCP_LOG_DEBUG("Worker thread started");

    while (true) {
        /* Check shutdown status */
        pthread_mutex_lock(&pool->shutdown_mutex);
        bool should_shutdown = pool->shutdown;
        pthread_mutex_unlock(&pool->shutdown_mutex);

        if (should_shutdown) {
            break;
        }

        /* Try to get an event */
        if (tcp_event_queue_pop(pool->queue, &event, true)) {
            tcp_process_event(&event);
            tcp_free_event_data(&event);
        }
    }

    TCP_LOG_DEBUG("Worker thread finished");
    return NULL;
}

/* Event queue implementation */
static tcp_event_queue_t* tcp_event_queue_create(int capacity)
{
    tcp_event_queue_t* queue = calloc(1, sizeof(tcp_event_queue_t));
    if (!queue) {
        return NULL;
    }

    queue->events = calloc(capacity, sizeof(tcp_event_t));
    if (!queue->events) {
        free(queue);
        return NULL;
    }

    queue->capacity = capacity;
    queue->head = 0;
    queue->tail = 0;
    queue->count = 0;

    if (pthread_mutex_init(&queue->mutex, NULL) != 0 ||
        pthread_cond_init(&queue->not_empty, NULL) != 0 ||
        pthread_cond_init(&queue->not_full, NULL) != 0) {
        free(queue->events);
        free(queue);
        return NULL;
    }

    return queue;
}

static void tcp_event_queue_destroy(tcp_event_queue_t* queue)
{
    if (!queue) {
        return;
    }

    /* Free any remaining events */
    tcp_event_t event;
    while (tcp_event_queue_pop(queue, &event, false)) {
        tcp_free_event_data(&event);
    }

    pthread_cond_destroy(&queue->not_full);
    pthread_cond_destroy(&queue->not_empty);
    pthread_mutex_destroy(&queue->mutex);
    free(queue->events);
    free(queue);
}

static tcp_error_code_t tcp_event_queue_push(tcp_event_queue_t* queue, const tcp_event_t* event)
{
    pthread_mutex_lock(&queue->mutex);

    /* Wait if queue is full (with timeout to avoid deadlock) */
    struct timespec timeout;
    clock_gettime(CLOCK_REALTIME, &timeout);
    timeout.tv_sec += 1; /* 1 second timeout */

    while (queue->count >= queue->capacity) {
        int ret = pthread_cond_timedwait(&queue->not_full, &queue->mutex, &timeout);
        if (ret == ETIMEDOUT) {
            pthread_mutex_unlock(&queue->mutex);
            TCP_LOG_WARN("Event queue push timeout - dropping event");
            return TCP_ERROR_WRITE_BUFFER_FULL;
        }
    }

    /* Copy event */
    queue->events[queue->tail] = *event;
    queue->tail = (queue->tail + 1) % queue->capacity;
    queue->count++;

    pthread_cond_signal(&queue->not_empty);
    pthread_mutex_unlock(&queue->mutex);

    return TCP_ERROR_NONE;
}

static bool tcp_event_queue_pop(tcp_event_queue_t* queue, tcp_event_t* event, bool wait)
{
    pthread_mutex_lock(&queue->mutex);

    if (wait) {
        while (queue->count == 0) {
            pthread_cond_wait(&queue->not_empty, &queue->mutex);
        }
    } else {
        if (queue->count == 0) {
            pthread_mutex_unlock(&queue->mutex);
            return false;
        }
    }

    /* Copy event */
    *event = queue->events[queue->head];
    memset(&queue->events[queue->head], 0, sizeof(tcp_event_t));
    queue->head = (queue->head + 1) % queue->capacity;
    queue->count--;

    pthread_cond_signal(&queue->not_full);
    pthread_mutex_unlock(&queue->mutex);

    return true;
}

/* Event processing */
static void tcp_process_event(const tcp_event_t* event)
{
    switch (event->type) {
        case TCP_EVENT_CLIENT_CONNECTED:
            if (event->server_event.server && 
                event->server_event.server->on_connected) {
                event->server_event.server->on_connected(
                    event->server_event.server,
                    (tcp_client_info_t*)&event->server_event.client_info);
            }
            break;

        case TCP_EVENT_CLIENT_DISCONNECTED:
            if (event->server_event.server && 
                event->server_event.server->on_disconnected) {
                event->server_event.server->on_disconnected(
                    event->server_event.server,
                    (tcp_client_info_t*)&event->server_event.client_info);
            }
            break;

        case TCP_EVENT_DATA_RECEIVED:
            if (event->data_event.server && 
                event->data_event.server->on_data_received) {
                event->data_event.server->on_data_received(
                    event->data_event.server,
                    (tcp_client_info_t*)&event->data_event.client_info,
                    event->data_event.data,
                    event->data_event.data_len);
            }
            break;

        case TCP_EVENT_ERROR:
            if (event->error_event.server && 
                event->error_event.server->on_error) {
                event->error_event.server->on_error(
                    event->error_event.server,
                    (tcp_client_info_t*)&event->error_event.client_info,
                    event->error_event.error_code,
                    event->error_event.error_msg);
            }
            break;

        case TCP_EVENT_CLIENT_CONNECTED_CB:
            if (event->client_event.client &&
                event->client_event.client->on_connected) {
                event->client_event.client->on_connected(event->client_event.client);
            }
            break;

        case TCP_EVENT_CLIENT_DATA_CB:
            if (event->client_data_event.client &&
                event->client_data_event.client->on_data) {
                event->client_data_event.client->on_data(
                    event->client_data_event.client,
                    event->client_data_event.data,
                    event->client_data_event.data_len);
            }
            break;

        case TCP_EVENT_CLIENT_DISCONNECTED_CB:
            if (event->client_event.client &&
                event->client_event.client->on_disconnected) {
                event->client_event.client->on_disconnected(event->client_event.client);
            }
            break;

        case TCP_EVENT_CLIENT_ERROR_CB:
            if (event->client_error_event.client &&
                event->client_error_event.client->on_error) {
                event->client_error_event.client->on_error(
                    event->client_error_event.client,
                    event->client_error_event.error_code,
                    event->client_error_event.error_msg);
            }
            break;

        default:
            TCP_LOG_WARN("Unknown event type: %d", event->type);
            break;
    }
}

static void tcp_free_event_data(tcp_event_t* event)
{
    /* Free dynamically allocated data in events */
    switch (event->type) {
        case TCP_EVENT_DATA_RECEIVED:
            free(event->data_event.data);
            break;
        case TCP_EVENT_ERROR:
            free(event->error_event.error_msg);
            break;
        case TCP_EVENT_CLIENT_DATA_CB:
            free(event->client_data_event.data);
            break;
        case TCP_EVENT_CLIENT_ERROR_CB:
            free(event->client_error_event.error_msg);
            break;
        default:
            /* No dynamic data to free for other event types */
            break;
    }
    
    /* Clear the event */
    memset(event, 0, sizeof(tcp_event_t));
}
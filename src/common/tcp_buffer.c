#include "tcp_buffer.h"
#include "tcp_internal.h"
#include <stdlib.h>
#include <string.h>

struct tcp_buffer {
    char* data;
    size_t capacity;
    size_t read_pos;
    size_t write_pos;
    size_t available;
    pthread_mutex_t mutex;
};

tcp_buffer_t* tcp_buffer_create(size_t size)
{
    if (size == 0) {
        return NULL;
    }

    tcp_buffer_t* buffer = calloc(1, sizeof(tcp_buffer_t));
    if (!buffer) {
        TCP_LOG_ERROR("Failed to allocate buffer structure");
        return NULL;
    }

    buffer->data = malloc(size);
    if (!buffer->data) {
        TCP_LOG_ERROR("Failed to allocate buffer data of size %zu", size);
        free(buffer);
        return NULL;
    }

    buffer->capacity = size;
    buffer->read_pos = 0;
    buffer->write_pos = 0;
    buffer->available = 0;

    if (pthread_mutex_init(&buffer->mutex, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize buffer mutex");
        free(buffer->data);
        free(buffer);
        return NULL;
    }

    return buffer;
}

void tcp_buffer_destroy(tcp_buffer_t* buffer)
{
    if (!buffer) {
        return;
    }

    pthread_mutex_destroy(&buffer->mutex);
    free(buffer->data);
    free(buffer);
}

size_t tcp_buffer_write(tcp_buffer_t* buffer, const char* data, size_t len)
{
    if (!buffer || !data || len == 0) {
        return 0;
    }

    pthread_mutex_lock(&buffer->mutex);

    size_t free_space = buffer->capacity - buffer->available;
    size_t to_write = len < free_space ? len : free_space;

    if (to_write == 0) {
        pthread_mutex_unlock(&buffer->mutex);
        return 0;
    }

    /* Handle wrap-around case */
    size_t end_space = buffer->capacity - buffer->write_pos;
    if (to_write <= end_space) {
        /* No wrap-around needed */
        memcpy(buffer->data + buffer->write_pos, data, to_write);
        buffer->write_pos = (buffer->write_pos + to_write) % buffer->capacity;
    } else {
        /* Need to wrap around */
        memcpy(buffer->data + buffer->write_pos, data, end_space);
        memcpy(buffer->data, data + end_space, to_write - end_space);
        buffer->write_pos = to_write - end_space;
    }

    buffer->available += to_write;

    pthread_mutex_unlock(&buffer->mutex);
    return to_write;
}

size_t tcp_buffer_read(tcp_buffer_t* buffer, char* data, size_t len)
{
    if (!buffer || !data || len == 0) {
        return 0;
    }

    pthread_mutex_lock(&buffer->mutex);

    size_t to_read = len < buffer->available ? len : buffer->available;

    if (to_read == 0) {
        pthread_mutex_unlock(&buffer->mutex);
        return 0;
    }

    /* Handle wrap-around case */
    size_t end_space = buffer->capacity - buffer->read_pos;
    if (to_read <= end_space) {
        /* No wrap-around needed */
        memcpy(data, buffer->data + buffer->read_pos, to_read);
        buffer->read_pos = (buffer->read_pos + to_read) % buffer->capacity;
    } else {
        /* Need to wrap around */
        memcpy(data, buffer->data + buffer->read_pos, end_space);
        memcpy(data + end_space, buffer->data, to_read - end_space);
        buffer->read_pos = to_read - end_space;
    }

    buffer->available -= to_read;

    pthread_mutex_unlock(&buffer->mutex);
    return to_read;
}

size_t tcp_buffer_peek(tcp_buffer_t* buffer, char* data, size_t len)
{
    if (!buffer || !data || len == 0) {
        return 0;
    }

    pthread_mutex_lock(&buffer->mutex);

    size_t to_peek = len < buffer->available ? len : buffer->available;

    if (to_peek == 0) {
        pthread_mutex_unlock(&buffer->mutex);
        return 0;
    }

    /* Handle wrap-around case */
    size_t end_space = buffer->capacity - buffer->read_pos;
    if (to_peek <= end_space) {
        /* No wrap-around needed */
        memcpy(data, buffer->data + buffer->read_pos, to_peek);
    } else {
        /* Need to wrap around */
        memcpy(data, buffer->data + buffer->read_pos, end_space);
        memcpy(data + end_space, buffer->data, to_peek - end_space);
    }

    pthread_mutex_unlock(&buffer->mutex);
    return to_peek;
}

size_t tcp_buffer_consume(tcp_buffer_t* buffer, size_t len)
{
    if (!buffer || len == 0) {
        return 0;
    }

    pthread_mutex_lock(&buffer->mutex);

    size_t to_consume = len < buffer->available ? len : buffer->available;
    
    buffer->read_pos = (buffer->read_pos + to_consume) % buffer->capacity;
    buffer->available -= to_consume;

    pthread_mutex_unlock(&buffer->mutex);
    return to_consume;
}

size_t tcp_buffer_get_available(tcp_buffer_t* buffer)
{
    if (!buffer) {
        return 0;
    }

    pthread_mutex_lock(&buffer->mutex);
    size_t available = buffer->available;
    pthread_mutex_unlock(&buffer->mutex);

    return available;
}

size_t tcp_buffer_get_free_space(tcp_buffer_t* buffer)
{
    if (!buffer) {
        return 0;
    }

    pthread_mutex_lock(&buffer->mutex);
    size_t free_space = buffer->capacity - buffer->available;
    pthread_mutex_unlock(&buffer->mutex);

    return free_space;
}

bool tcp_buffer_is_empty(tcp_buffer_t* buffer)
{
    return tcp_buffer_get_available(buffer) == 0;
}

bool tcp_buffer_is_full(tcp_buffer_t* buffer)
{
    return tcp_buffer_get_free_space(buffer) == 0;
}

void tcp_buffer_clear(tcp_buffer_t* buffer)
{
    if (!buffer) {
        return;
    }

    pthread_mutex_lock(&buffer->mutex);
    buffer->read_pos = 0;
    buffer->write_pos = 0;
    buffer->available = 0;
    pthread_mutex_unlock(&buffer->mutex);
}

size_t tcp_buffer_get_capacity(tcp_buffer_t* buffer)
{
    return buffer ? buffer->capacity : 0;
}
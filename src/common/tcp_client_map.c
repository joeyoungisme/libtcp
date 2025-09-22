#include "tcp_client_map.h"
#include "tcp_internal.h"
#include "tcp_buffer.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Hash table bucket */
typedef struct tcp_client_bucket {
    tcp_internal_client_t* client;
    struct tcp_client_bucket* next;
} tcp_client_bucket_t;

/* Client map structure */
struct tcp_client_map {
    tcp_client_bucket_t** buckets;
    int capacity;
    int count;
    pthread_rwlock_t rwlock;
};

/* Hash function for client ID */
static unsigned int tcp_hash_client_id(uint32_t client_id, int capacity)
{
    /* Simple hash function */
    return client_id % capacity;
}

tcp_client_map_t* tcp_client_map_create(int initial_capacity)
{
    if (initial_capacity <= 0) {
        TCP_LOG_ERROR("Invalid client map capacity: %d", initial_capacity);
        return NULL;
    }

    tcp_client_map_t* map = calloc(1, sizeof(tcp_client_map_t));
    if (!map) {
        TCP_LOG_ERROR("Failed to allocate client map");
        return NULL;
    }

    map->buckets = calloc(initial_capacity, sizeof(tcp_client_bucket_t*));
    if (!map->buckets) {
        TCP_LOG_ERROR("Failed to allocate client map buckets");
        free(map);
        return NULL;
    }

    map->capacity = initial_capacity;
    map->count = 0;

    if (pthread_rwlock_init(&map->rwlock, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize client map rwlock");
        free(map->buckets);
        free(map);
        return NULL;
    }

    TCP_LOG_DEBUG("Created client map with capacity %d", initial_capacity);
    return map;
}

void tcp_client_map_destroy(tcp_client_map_t* map)
{
    if (!map) {
        return;
    }

    TCP_LOG_DEBUG("Destroying client map");

    /* Free all buckets and clients */
    for (int i = 0; i < map->capacity; i++) {
        tcp_client_bucket_t* bucket = map->buckets[i];
        while (bucket) {
            tcp_client_bucket_t* next = bucket->next;
            
            if (bucket->client) {
                /* Clean up client resources */
                if (bucket->client->socket_fd != -1) {
                    close(bucket->client->socket_fd);
                }
                if (bucket->client->rx_buffer) {
                    tcp_buffer_destroy(bucket->client->rx_buffer);
                }
                if (bucket->client->tx_buffer) {
                    tcp_buffer_destroy(bucket->client->tx_buffer);
                }
                pthread_mutex_destroy(&bucket->client->mutex);
                free(bucket->client);
            }
            
            free(bucket);
            bucket = next;
        }
    }

    pthread_rwlock_destroy(&map->rwlock);
    free(map->buckets);
    free(map);
}

tcp_error_code_t tcp_client_map_add(tcp_client_map_t* map, tcp_internal_client_t* client)
{
    if (!map || !client) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_rwlock_wrlock(&map->rwlock);

    unsigned int bucket_index = tcp_hash_client_id(client->client_id, map->capacity);

    /* Check if client already exists */
    tcp_client_bucket_t* bucket = map->buckets[bucket_index];
    while (bucket) {
        if (bucket->client && bucket->client->client_id == client->client_id) {
            pthread_rwlock_unlock(&map->rwlock);
            TCP_LOG_WARN("Client %u already exists in map", client->client_id);
            return TCP_ERROR_INVALID_ARGUMENT;
        }
        bucket = bucket->next;
    }

    /* Create new bucket */
    tcp_client_bucket_t* new_bucket = calloc(1, sizeof(tcp_client_bucket_t));
    if (!new_bucket) {
        pthread_rwlock_unlock(&map->rwlock);
        TCP_LOG_ERROR("Failed to allocate client bucket");
        return TCP_ERROR_OUT_OF_MEMORY;
    }

    new_bucket->client = client;
    new_bucket->next = map->buckets[bucket_index];
    map->buckets[bucket_index] = new_bucket;
    map->count++;

    pthread_rwlock_unlock(&map->rwlock);

    TCP_LOG_DEBUG("Added client %u to map (count: %d)", client->client_id, map->count);
    return TCP_ERROR_NONE;
}

tcp_internal_client_t* tcp_client_map_remove(tcp_client_map_t* map, uint32_t client_id)
{
    if (!map) {
        return NULL;
    }

    pthread_rwlock_wrlock(&map->rwlock);

    unsigned int bucket_index = tcp_hash_client_id(client_id, map->capacity);
    tcp_client_bucket_t* bucket = map->buckets[bucket_index];
    tcp_client_bucket_t* prev = NULL;

    while (bucket) {
        if (bucket->client && bucket->client->client_id == client_id) {
            /* Remove from list */
            if (prev) {
                prev->next = bucket->next;
            } else {
                map->buckets[bucket_index] = bucket->next;
            }

            tcp_internal_client_t* client = bucket->client;
            free(bucket);
            map->count--;

            pthread_rwlock_unlock(&map->rwlock);

            TCP_LOG_DEBUG("Removed client %u from map (count: %d)", client_id, map->count);
            return client;
        }

        prev = bucket;
        bucket = bucket->next;
    }

    pthread_rwlock_unlock(&map->rwlock);
    return NULL;
}

tcp_internal_client_t* tcp_client_map_find(tcp_client_map_t* map, uint32_t client_id)
{
    if (!map) {
        return NULL;
    }

    pthread_rwlock_rdlock(&map->rwlock);

    unsigned int bucket_index = tcp_hash_client_id(client_id, map->capacity);
    tcp_client_bucket_t* bucket = map->buckets[bucket_index];

    while (bucket) {
        if (bucket->client && bucket->client->client_id == client_id) {
            tcp_internal_client_t* client = bucket->client;
            pthread_rwlock_unlock(&map->rwlock);
            return client;
        }
        bucket = bucket->next;
    }

    pthread_rwlock_unlock(&map->rwlock);
    return NULL;
}

int tcp_client_map_get_count(tcp_client_map_t* map)
{
    if (!map) {
        return -1;
    }

    pthread_rwlock_rdlock(&map->rwlock);
    int count = map->count;
    pthread_rwlock_unlock(&map->rwlock);

    return count;
}

int tcp_client_map_remove_all(tcp_client_map_t* map,
                              void (*callback)(tcp_internal_client_t*, void*),
                              void* user_data)
{
    if (!map) {
        return -1;
    }

    pthread_rwlock_wrlock(&map->rwlock);

    int removed_count = 0;

    for (int i = 0; i < map->capacity; i++) {
        tcp_client_bucket_t* bucket = map->buckets[i];
        
        while (bucket) {
            tcp_client_bucket_t* next = bucket->next;
            
            if (bucket->client) {
                if (callback) {
                    callback(bucket->client, user_data);
                }
                
                /* Clean up client resources */
                if (bucket->client->socket_fd != -1) {
                    close(bucket->client->socket_fd);
                }
                if (bucket->client->rx_buffer) {
                    tcp_buffer_destroy(bucket->client->rx_buffer);
                }
                if (bucket->client->tx_buffer) {
                    tcp_buffer_destroy(bucket->client->tx_buffer);
                }
                pthread_mutex_destroy(&bucket->client->mutex);
                free(bucket->client);
                
                removed_count++;
            }
            
            free(bucket);
            bucket = next;
        }
        
        map->buckets[i] = NULL;
    }

    map->count = 0;
    pthread_rwlock_unlock(&map->rwlock);

    TCP_LOG_DEBUG("Removed all clients from map: %d clients", removed_count);
    return removed_count;
}

tcp_error_code_t tcp_client_map_foreach(tcp_client_map_t* map,
                                        int (*callback)(tcp_internal_client_t*, void*),
                                        void* user_data)
{
    if (!map || !callback) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_rwlock_rdlock(&map->rwlock);

    for (int i = 0; i < map->capacity; i++) {
        tcp_client_bucket_t* bucket = map->buckets[i];
        
        while (bucket) {
            if (bucket->client) {
                int result = callback(bucket->client, user_data);
                if (result != 0) {
                    /* Callback requested to stop iteration */
                    pthread_rwlock_unlock(&map->rwlock);
                    return TCP_ERROR_NONE;
                }
            }
            bucket = bucket->next;
        }
    }

    pthread_rwlock_unlock(&map->rwlock);
    return TCP_ERROR_NONE;
}
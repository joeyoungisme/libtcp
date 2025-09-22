#ifndef TCP_CLIENT_MAP_H
#define TCP_CLIENT_MAP_H

#include "tcp_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Create a new client map for managing connected clients
 * @param initial_capacity Initial hash table capacity
 * @return Client map instance on success, NULL on failure
 */
tcp_client_map_t* tcp_client_map_create(int initial_capacity);

/**
 * Destroy client map and free all resources
 * @param map Client map to destroy
 * @note This does not close client connections - call tcp_client_map_remove_all first
 */
void tcp_client_map_destroy(tcp_client_map_t* map);

/**
 * Add a client to the map
 * @param map Client map
 * @param client Client to add
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_client_map_add(tcp_client_map_t* map, tcp_internal_client_t* client);

/**
 * Remove a client from the map
 * @param map Client map
 * @param client_id Client ID to remove
 * @return Removed client on success, NULL if not found
 * @note Caller is responsible for freeing the returned client
 */
tcp_internal_client_t* tcp_client_map_remove(tcp_client_map_t* map, uint32_t client_id);

/**
 * Find a client by ID
 * @param map Client map
 * @param client_id Client ID to find
 * @return Client if found, NULL otherwise
 * @note Returned pointer is valid only while holding appropriate locks
 */
tcp_internal_client_t* tcp_client_map_find(tcp_client_map_t* map, uint32_t client_id);

/**
 * Get current number of clients in map
 * @param map Client map
 * @return Number of clients, -1 on error
 */
int tcp_client_map_get_count(tcp_client_map_t* map);

/**
 * Remove all clients from map
 * @param map Client map
 * @param callback Optional callback called for each removed client
 * @param user_data User data passed to callback
 * @return Number of clients removed, -1 on error
 */
int tcp_client_map_remove_all(tcp_client_map_t* map, 
                              void (*callback)(tcp_internal_client_t*, void*), 
                              void* user_data);

/**
 * Iterate over all clients in map
 * @param map Client map
 * @param callback Callback function called for each client
 * @param user_data User data passed to callback
 * @return TCP_ERROR_NONE on success, error code on failure
 * @note Callback should not modify the map structure
 */
tcp_error_code_t tcp_client_map_foreach(tcp_client_map_t* map, 
                                        int (*callback)(tcp_internal_client_t*, void*), 
                                        void* user_data);

#ifdef __cplusplus
}
#endif

#endif /* TCP_CLIENT_MAP_H */
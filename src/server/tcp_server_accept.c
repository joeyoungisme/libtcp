#include "tcp_internal.h"
#include "tcp_client_map.h"
#include "tcp_buffer.h"
#include "tcp_socket_utils.h"
#include "tcp_epoll.h"
#include "tcp_thread_pool.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

/* Helper function to create internal client structure */
static tcp_internal_client_t* tcp_create_internal_client(tcp_server_t* server, int client_fd,
                                                         const struct sockaddr* addr, socklen_t addr_len);

/* Helper function to submit client connected event */
static void tcp_submit_client_connected_event(tcp_server_t* server, tcp_internal_client_t* client);

/* Helper function to update server statistics */
static void tcp_update_server_stats_connected(tcp_server_t* server);

tcp_error_code_t tcp_server_handle_accept(tcp_server_t* server)
{
    if (!server || server->listen_fd == -1) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    /* Accept new connections */
    while (true) {
        struct sockaddr_storage client_addr;
        socklen_t addr_len = sizeof(client_addr);
        
        int client_fd = tcp_socket_accept(server->listen_fd, 
                                          (struct sockaddr*)&client_addr, &addr_len);
        if (client_fd == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* No more connections to accept */
                break;
            } else {
                TCP_LOG_ERROR("Accept failed: %s", strerror(errno));
                pthread_mutex_lock(&server->stats_mutex);
                server->stats.accept_errors++;
                pthread_mutex_unlock(&server->stats_mutex);
                return TCP_ERROR_INSUFFICIENT_RESOURCES;
            }
        }

        /* Check connection limit */
        int current_count = tcp_client_map_get_count(server->clients);
        if (current_count >= server->config.max_connections) {
            TCP_LOG_WARN("Connection limit reached (%d), rejecting client", 
                         server->config.max_connections);
            tcp_socket_close(client_fd);
            continue;
        }

        /* Set socket options */
        tcp_socket_set_options(client_fd, server->config.keepalive_interval_sec);

        /* Create internal client structure */
        tcp_internal_client_t* client = tcp_create_internal_client(server, client_fd,
                                                                   (struct sockaddr*)&client_addr, 
                                                                   addr_len);
        if (!client) {
            TCP_LOG_ERROR("Failed to create internal client structure");
            tcp_socket_close(client_fd);
            continue;
        }

        /* Add client to map */
        tcp_error_code_t err = tcp_client_map_add(server->clients, client);
        if (err != TCP_ERROR_NONE) {
            TCP_LOG_ERROR("Failed to add client to map: %s", tcp_error_to_string(err));
            tcp_buffer_destroy(client->rx_buffer);
            tcp_buffer_destroy(client->tx_buffer);
            pthread_mutex_destroy(&client->mutex);
            free(client);
            tcp_socket_close(client_fd);
            continue;
        }

        /* Add client socket to epoll */
        err = tcp_epoll_add(server->epoll_fd, client_fd, EPOLLIN | EPOLLET, client);
        if (err != TCP_ERROR_NONE) {
            TCP_LOG_ERROR("Failed to add client socket to epoll: %s", tcp_error_to_string(err));
            tcp_client_map_remove(server->clients, client->client_id);
            tcp_buffer_destroy(client->rx_buffer);
            tcp_buffer_destroy(client->tx_buffer);
            pthread_mutex_destroy(&client->mutex);
            free(client);
            tcp_socket_close(client_fd);
            continue;
        }

        /* Update statistics */
        tcp_update_server_stats_connected(server);

        /* Submit client connected event */
        tcp_submit_client_connected_event(server, client);

        /* Log successful connection */
        char addr_str[INET6_ADDRSTRLEN];
        if (tcp_socket_addr_to_string((struct sockaddr*)&client_addr, addr_len,
                                      addr_str, sizeof(addr_str)) == TCP_ERROR_NONE) {
            TCP_LOG_INFO("Client %u connected from %s:%d", 
                         client->client_id, addr_str, 
                         tcp_socket_get_port((struct sockaddr*)&client_addr, addr_len));
        } else {
            TCP_LOG_INFO("Client %u connected", client->client_id);
        }
    }

    return TCP_ERROR_NONE;
}

static tcp_internal_client_t* tcp_create_internal_client(tcp_server_t* server, int client_fd,
                                                         const struct sockaddr* addr, socklen_t addr_len)
{
    tcp_internal_client_t* client = calloc(1, sizeof(tcp_internal_client_t));
    if (!client) {
        TCP_LOG_ERROR("Failed to allocate internal client structure");
        return NULL;
    }

    /* Generate unique client ID */
    client->client_id = atomic_fetch_add(&server->next_client_id, 1);
    client->socket_fd = client_fd;
    client->state = TCP_CLIENT_STATE_CONNECTED;
    atomic_init(&client->marked_for_deletion, false);

    /* Initialize mutex */
    if (pthread_mutex_init(&client->mutex, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize client mutex");
        free(client);
        return NULL;
    }

    /* Create buffers */
    client->rx_buffer = tcp_buffer_create(server->config.rx_buffer_size);
    client->tx_buffer = tcp_buffer_create(server->config.tx_buffer_size);
    if (!client->rx_buffer || !client->tx_buffer) {
        TCP_LOG_ERROR("Failed to create client buffers");
        if (client->rx_buffer) tcp_buffer_destroy(client->rx_buffer);
        if (client->tx_buffer) tcp_buffer_destroy(client->tx_buffer);
        pthread_mutex_destroy(&client->mutex);
        free(client);
        return NULL;
    }

    /* Fill client info structure */
    client->info.client_id = client->client_id;
    client->info.bytes_received = 0;
    client->info.bytes_sent = 0;
    client->info.connected_time = time(NULL);
    client->info.is_ipv6 = tcp_socket_is_ipv6(addr);

    /* Copy address */
    if (addr_len <= sizeof(client->info.remote_addr)) {
        memcpy(&client->info.remote_addr, addr, addr_len);
        client->info.remote_addr_len = addr_len;
    } else {
        TCP_LOG_WARN("Address length too large: %d", addr_len);
        memset(&client->info.remote_addr, 0, sizeof(client->info.remote_addr));
        client->info.remote_addr_len = 0;
    }

    client->last_activity = time(NULL);

    return client;
}

static void tcp_submit_client_connected_event(tcp_server_t* server, tcp_internal_client_t* client)
{
    tcp_event_t event;
    memset(&event, 0, sizeof(event));
    
    event.type = TCP_EVENT_CLIENT_CONNECTED;
    event.server_event.server = server;
    event.server_event.client_info = client->info;

    tcp_error_code_t err = tcp_thread_pool_submit(server->callback_pool, &event);
    if (err != TCP_ERROR_NONE) {
        TCP_LOG_WARN("Failed to submit client connected event: %s", tcp_error_to_string(err));
    }
}

static void tcp_update_server_stats_connected(tcp_server_t* server)
{
    pthread_mutex_lock(&server->stats_mutex);
    server->stats.current_connections++;
    server->stats.total_connections++;
    pthread_mutex_unlock(&server->stats_mutex);
}
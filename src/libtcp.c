#include "libtcp.h"
#include "tcp_internal.h"
#include "tcp_thread_pool.h"
#include "tcp_client_map.h"
#include "tcp_buffer.h"
#include "tcp_epoll.h"
#include "tcp_socket_utils.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

/* ============================================================================
 * Configuration Functions
 * ============================================================================ */

tcp_server_config_t tcp_server_config_default(void)
{
    tcp_server_config_t config = {
        .max_connections = TCP_DEFAULT_MAX_CONNECTIONS,
        .epoll_timeout_ms = TCP_DEFAULT_EPOLL_TIMEOUT_MS,
        .thread_pool_size = TCP_DEFAULT_THREAD_POOL_SIZE,
        .event_queue_size = TCP_DEFAULT_EVENT_QUEUE_SIZE,
        .rx_buffer_size = TCP_DEFAULT_RX_BUFFER_SIZE,
        .tx_buffer_size = TCP_DEFAULT_TX_BUFFER_SIZE,
        .connection_timeout_sec = TCP_DEFAULT_CONNECTION_TIMEOUT_SEC,
        .keepalive_interval_sec = TCP_DEFAULT_KEEPALIVE_INTERVAL_SEC
    };
    return config;
}

tcp_client_config_t tcp_client_config_default(void)
{
    tcp_client_config_t config = {
        .rx_buffer_size = TCP_DEFAULT_RX_BUFFER_SIZE,
        .tx_buffer_size = TCP_DEFAULT_TX_BUFFER_SIZE,
        .connection_timeout_sec = TCP_DEFAULT_CONNECTION_TIMEOUT_SEC,
        .keepalive_interval_sec = TCP_DEFAULT_KEEPALIVE_INTERVAL_SEC
    };
    return config;
}

/* ============================================================================
 * Server API Implementation
 * ============================================================================ */

tcp_server_t* tcp_server_create(const tcp_server_config_t* config)
{
    tcp_server_t* server = calloc(1, sizeof(tcp_server_t));
    if (!server) {
        TCP_LOG_ERROR("Failed to allocate server structure");
        return NULL;
    }

    /* Initialize configuration */
    server->config = config ? *config : tcp_server_config_default();
    
    /* Initialize state */
    server->listen_fd = -1;
    server->epoll_fd = -1;
    server->is_running = false;
    atomic_init(&server->next_client_id, 1);
    
    /* Initialize mutex and condition variable */
    if (pthread_mutex_init(&server->mutex, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize server mutex");
        free(server);
        return NULL;
    }
    
    if (pthread_mutex_init(&server->stats_mutex, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize stats mutex");
        pthread_mutex_destroy(&server->mutex);
        free(server);
        return NULL;
    }
    
    if (pthread_cond_init(&server->stop_cond, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize stop condition variable");
        pthread_mutex_destroy(&server->stats_mutex);
        pthread_mutex_destroy(&server->mutex);
        free(server);
        return NULL;
    }

    /* Create client map */
    server->clients = tcp_client_map_create(server->config.max_connections / 4);
    if (!server->clients) {
        TCP_LOG_ERROR("Failed to create client map");
        pthread_cond_destroy(&server->stop_cond);
        pthread_mutex_destroy(&server->stats_mutex);
        pthread_mutex_destroy(&server->mutex);
        free(server);
        return NULL;
    }

    /* Initialize statistics */
    memset(&server->stats, 0, sizeof(server->stats));

    TCP_LOG_INFO("TCP server created with max_connections=%d", server->config.max_connections);
    return server;
}

void tcp_server_destroy(tcp_server_t* server)
{
    if (!server) {
        return;
    }

    TCP_LOG_INFO("Destroying TCP server");

    /* Stop server if running */
    if (server->is_running) {
        tcp_server_stop(server);
    }

    /* Clean up resources */
    if (server->clients) {
        tcp_client_map_destroy(server->clients);
    }
    
    if (server->callback_pool) {
        tcp_thread_pool_destroy(server->callback_pool);
    }
    
    if (server->listen_fd != -1) {
        tcp_socket_close(server->listen_fd);
    }
    
    if (server->epoll_fd != -1) {
        tcp_epoll_close(server->epoll_fd);
    }

    pthread_cond_destroy(&server->stop_cond);
    pthread_mutex_destroy(&server->stats_mutex);
    pthread_mutex_destroy(&server->mutex);
    
    free(server);
}

tcp_error_code_t tcp_server_bind(tcp_server_t* server, const char* address, uint16_t port, bool is_ipv6)
{
    if (!server || !address) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&server->mutex);
    
    if (server->is_running) {
        pthread_mutex_unlock(&server->mutex);
        return TCP_ERROR_INVALID_STATE;
    }
    
    if (server->listen_fd != -1) {
        tcp_socket_close(server->listen_fd);
    }

    /* Create listening socket */
    server->listen_fd = tcp_socket_create_listener(address, port, is_ipv6, server->config.max_connections);
    if (server->listen_fd == -1) {
        pthread_mutex_unlock(&server->mutex);
        return TCP_ERROR_ADDRESS_PARSE_FAILED;
    }

    server->is_ipv6 = is_ipv6;
    
    pthread_mutex_unlock(&server->mutex);
    
    TCP_LOG_INFO("Server bound to %s:%d (IPv%d)", address, port, is_ipv6 ? 6 : 4);
    return TCP_ERROR_NONE;
}

/* Forward declaration for I/O threads */
static void* tcp_server_io_thread(void* arg);

tcp_error_code_t tcp_server_start(tcp_server_t* server,
                                  tcp_on_client_connected_t on_connected,
                                  tcp_on_client_disconnected_t on_disconnected,
                                  tcp_on_data_received_t on_data_received,
                                  tcp_on_error_t on_error)
{
    if (!server || !on_connected || !on_disconnected || !on_data_received) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&server->mutex);
    
    if (server->listen_fd == -1) {
        pthread_mutex_unlock(&server->mutex);
        return TCP_ERROR_INVALID_STATE;
    }
    
    if (server->is_running) {
        pthread_mutex_unlock(&server->mutex);
        return TCP_ERROR_INVALID_STATE;
    }

    /* Create epoll instance */
    server->epoll_fd = tcp_epoll_create();
    if (server->epoll_fd == -1) {
        pthread_mutex_unlock(&server->mutex);
        return TCP_ERROR_INSUFFICIENT_RESOURCES;
    }

    /* Create callback thread pool */
    server->callback_pool = tcp_thread_pool_create(server->config.thread_pool_size, 
                                                   server->config.event_queue_size);
    if (!server->callback_pool) {
        tcp_epoll_close(server->epoll_fd);
        server->epoll_fd = -1;
        pthread_mutex_unlock(&server->mutex);
        return TCP_ERROR_INSUFFICIENT_RESOURCES;
    }

    /* Set callbacks */
    server->on_connected = on_connected;
    server->on_disconnected = on_disconnected;
    server->on_data_received = on_data_received;
    server->on_error = on_error;

    /* Add listening socket to epoll */
    tcp_error_code_t err = tcp_epoll_add(server->epoll_fd, server->listen_fd, EPOLLIN, server);
    if (err != TCP_ERROR_NONE) {
        tcp_thread_pool_destroy(server->callback_pool);
        server->callback_pool = NULL;
        tcp_epoll_close(server->epoll_fd);
        server->epoll_fd = -1;
        pthread_mutex_unlock(&server->mutex);
        return err;
    }

    /* Start I/O thread */
    server->is_running = true;
    if (pthread_create(&server->io_thread, NULL, tcp_server_io_thread, server) != 0) {
        server->is_running = false;
        tcp_thread_pool_destroy(server->callback_pool);
        server->callback_pool = NULL;
        tcp_epoll_close(server->epoll_fd);
        server->epoll_fd = -1;
        pthread_mutex_unlock(&server->mutex);
        return TCP_ERROR_INSUFFICIENT_RESOURCES;
    }

    pthread_mutex_unlock(&server->mutex);
    
    TCP_LOG_INFO("TCP server started");
    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_server_stop(tcp_server_t* server)
{
    if (!server) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&server->mutex);
    
    if (!server->is_running) {
        pthread_mutex_unlock(&server->mutex);
        return TCP_ERROR_INVALID_STATE;
    }

    /* Signal stop */
    server->is_running = false;
    
    pthread_mutex_unlock(&server->mutex);

    /* Wait for I/O thread to finish */
    pthread_join(server->io_thread, NULL);
    
    TCP_LOG_INFO("TCP server stopped");
    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_server_send(tcp_server_t* server, uint32_t client_id, const char* data, size_t len)
{
    if (!server || !data || len == 0) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    return tcp_server_send_to_client(server, client_id, data, len);
}

tcp_error_code_t tcp_server_close_client(tcp_server_t* server, uint32_t client_id)
{
    if (!server) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    return tcp_server_close_client_connection(server, client_id);
}

int tcp_server_get_client_count(tcp_server_t* server)
{
    if (!server || !server->clients) {
        return -1;
    }

    return tcp_client_map_get_count(server->clients);
}

tcp_error_code_t tcp_server_get_stats(tcp_server_t* server, tcp_server_stats_t* stats)
{
    if (!server || !stats) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&server->stats_mutex);
    *stats = server->stats;
    pthread_mutex_unlock(&server->stats_mutex);

    return TCP_ERROR_NONE;
}

/* ============================================================================
 * Client API Implementation - Functions are in src/client/tcp_client.c
 * ============================================================================ */

/* ============================================================================
 * I/O Thread Implementation
 * ============================================================================ */

static void* tcp_server_io_thread(void* arg)
{
    tcp_server_t* server = (tcp_server_t*)arg;
    struct epoll_event events[TCP_MAX_EVENTS];
    
    TCP_LOG_INFO("Server I/O thread started");

    while (server->is_running) {
        int event_count = tcp_epoll_wait(server->epoll_fd, events, TCP_MAX_EVENTS, 
                                         server->config.epoll_timeout_ms);
        
        if (event_count == -1) {
            if (errno == EINTR) {
                continue;
            }
            TCP_LOG_ERROR("Server epoll_wait failed: %s", strerror(errno));
            break;
        }

        for (int i = 0; i < event_count; i++) {
            void* event_data = events[i].data.ptr;
            uint32_t event_flags = events[i].events;
            
            if (event_data == server) {
                /* Event on listening socket - new connection */
                if (event_flags & EPOLLIN) {
                    tcp_server_handle_accept(server);
                }
            } else {
                /* Event on client socket */
                tcp_internal_client_t* client = (tcp_internal_client_t*)event_data;
                tcp_server_handle_client_event(server, client, event_flags);
            }
        }
    }

    TCP_LOG_INFO("Server I/O thread finished");
    return NULL;
}


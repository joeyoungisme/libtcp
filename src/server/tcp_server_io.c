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

/* Forward declarations */
static tcp_error_code_t tcp_server_handle_client_read(tcp_server_t* server, tcp_internal_client_t* client);
static tcp_error_code_t tcp_server_handle_client_write(tcp_server_t* server, tcp_internal_client_t* client);
static void tcp_server_disconnect_client(tcp_server_t* server, tcp_internal_client_t* client, bool notify);
static void tcp_submit_client_disconnected_event(tcp_server_t* server, tcp_internal_client_t* client);
static void tcp_submit_data_received_event(tcp_server_t* server, tcp_internal_client_t* client, 
                                           const char* data, size_t len);
static void tcp_submit_error_event(tcp_server_t* server, tcp_internal_client_t* client,
                                   tcp_error_code_t error_code, const char* error_msg);
static void tcp_update_server_stats_disconnected(tcp_server_t* server);
static void tcp_update_server_stats_bytes_received(tcp_server_t* server, size_t bytes);
static void tcp_update_server_stats_bytes_sent(tcp_server_t* server, size_t bytes);

tcp_error_code_t tcp_server_handle_client_event(tcp_server_t* server, tcp_internal_client_t* client, uint32_t events)
{
    if (!server || !client) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    /* Check if client is marked for deletion */
    if (atomic_load(&client->marked_for_deletion)) {
        TCP_LOG_DEBUG("Ignoring event for client %u marked for deletion", client->client_id);
        return TCP_ERROR_NONE;
    }

    /* Handle error conditions */
    if (events & (EPOLLERR | EPOLLHUP)) {
        TCP_LOG_INFO("Client %u connection error/hangup (events: 0x%x)", client->client_id, events);
        tcp_server_disconnect_client(server, client, true);
        return TCP_ERROR_NONE;
    }

    tcp_error_code_t result = TCP_ERROR_NONE;

    /* Handle read events */
    if (events & EPOLLIN) {
        result = tcp_server_handle_client_read(server, client);
        if (result != TCP_ERROR_NONE) {
            tcp_server_disconnect_client(server, client, true);
            return result;
        }
    }

    /* Handle write events */
    if (events & EPOLLOUT) {
        result = tcp_server_handle_client_write(server, client);
        if (result != TCP_ERROR_NONE) {
            tcp_server_disconnect_client(server, client, true);
            return result;
        }
    }

    /* Update last activity time */
    client->last_activity = time(NULL);

    return TCP_ERROR_NONE;
}

static tcp_error_code_t tcp_server_handle_client_read(tcp_server_t* server, tcp_internal_client_t* client)
{
    char temp_buffer[8192];
    ssize_t bytes_read;
    bool connection_closed = false;

    while (true) {
        bytes_read = tcp_socket_read(client->socket_fd, temp_buffer, sizeof(temp_buffer));
        
        if (bytes_read > 0) {
            /* Data received */
            size_t bytes_written = tcp_buffer_write(client->rx_buffer, temp_buffer, bytes_read);
            if (bytes_written < (size_t)bytes_read) {
                TCP_LOG_WARN("Client %u receive buffer full, dropping %zd bytes", 
                             client->client_id, bytes_read - bytes_written);
                pthread_mutex_lock(&server->stats_mutex);
                server->stats.receive_errors++;
                pthread_mutex_unlock(&server->stats_mutex);
            }

            /* Update statistics */
            client->info.bytes_received += bytes_read;
            tcp_update_server_stats_bytes_received(server, bytes_read);

            /* Process complete data packets */
            while (tcp_buffer_get_available(client->rx_buffer) > 0) {
                char data_buffer[4096];
                size_t available = tcp_buffer_peek(client->rx_buffer, data_buffer, sizeof(data_buffer));
                
                if (available > 0) {
                    /* For now, we treat each read as a complete message */
                    /* In a real implementation, you might want to implement framing */
                    tcp_buffer_consume(client->rx_buffer, available);
                    tcp_submit_data_received_event(server, client, data_buffer, available);
                } else {
                    break;
                }
            }

        } else if (bytes_read == 0) {
            /* Connection closed by client */
            TCP_LOG_INFO("Client %u closed connection", client->client_id);
            connection_closed = true;
            break;
            
        } else {
            /* Error or would block */
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* No more data available */
                break;
            } else {
                TCP_LOG_ERROR("Read error for client %u: %s", client->client_id, strerror(errno));
                pthread_mutex_lock(&server->stats_mutex);
                server->stats.receive_errors++;
                pthread_mutex_unlock(&server->stats_mutex);
                
                tcp_submit_error_event(server, client, TCP_ERROR_READ_FAILED, strerror(errno));
                return TCP_ERROR_READ_FAILED;
            }
        }
    }

    if (connection_closed) {
        tcp_server_disconnect_client(server, client, true);
    }

    return TCP_ERROR_NONE;
}

static tcp_error_code_t tcp_server_handle_client_write(tcp_server_t* server, tcp_internal_client_t* client)
{
    while (tcp_buffer_get_available(client->tx_buffer) > 0) {
        char temp_buffer[8192];
        size_t available = tcp_buffer_peek(client->tx_buffer, temp_buffer, sizeof(temp_buffer));
        
        if (available == 0) {
            break;
        }

        ssize_t bytes_written = tcp_socket_write(client->socket_fd, temp_buffer, available);
        
        if (bytes_written > 0) {
            /* Data sent successfully */
            tcp_buffer_consume(client->tx_buffer, bytes_written);
            
            /* Update statistics */
            client->info.bytes_sent += bytes_written;
            tcp_update_server_stats_bytes_sent(server, bytes_written);
            
        } else if (bytes_written == 0) {
            /* Should not happen with TCP */
            break;
            
        } else {
            /* Error or would block */
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* Socket buffer full, will try again later */
                break;
            } else {
                TCP_LOG_ERROR("Write error for client %u: %s", client->client_id, strerror(errno));
                pthread_mutex_lock(&server->stats_mutex);
                server->stats.send_errors++;
                pthread_mutex_unlock(&server->stats_mutex);
                
                tcp_submit_error_event(server, client, TCP_ERROR_WRITE_FAILED, strerror(errno));
                return TCP_ERROR_WRITE_FAILED;
            }
        }
    }

    /* If send buffer is empty, remove EPOLLOUT interest */
    if (tcp_buffer_get_available(client->tx_buffer) == 0) {
        tcp_epoll_modify(server->epoll_fd, client->socket_fd, EPOLLIN | EPOLLET, client);
    }

    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_server_send_to_client(tcp_server_t* server, uint32_t client_id, 
                                           const char* data, size_t len)
{
    if (!server || !data || len == 0) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    /* Find client */
    tcp_internal_client_t* client = tcp_client_map_find(server->clients, client_id);
    if (!client) {
        return TCP_ERROR_CLIENT_NOT_FOUND;
    }

    /* Check if client is still connected */
    if (client->state != TCP_CLIENT_STATE_CONNECTED || 
        atomic_load(&client->marked_for_deletion)) {
        return TCP_ERROR_INVALID_STATE;
    }

    pthread_mutex_lock(&client->mutex);

    /* Try to write data to buffer */
    size_t bytes_written = tcp_buffer_write(client->tx_buffer, data, len);
    if (bytes_written < len) {
        pthread_mutex_unlock(&client->mutex);
        TCP_LOG_WARN("Client %u send buffer full", client_id);
        return TCP_ERROR_WRITE_BUFFER_FULL;
    }

    /* Add EPOLLOUT interest if not already set */
    tcp_epoll_modify(server->epoll_fd, client->socket_fd, EPOLLIN | EPOLLOUT | EPOLLET, client);

    pthread_mutex_unlock(&client->mutex);

    TCP_LOG_DEBUG("Queued %zu bytes for client %u", len, client_id);
    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_server_close_client_connection(tcp_server_t* server, uint32_t client_id)
{
    if (!server) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    /* Find client */
    tcp_internal_client_t* client = tcp_client_map_find(server->clients, client_id);
    if (!client) {
        return TCP_ERROR_CLIENT_NOT_FOUND;
    }

    TCP_LOG_INFO("Closing client %u connection", client_id);
    tcp_server_disconnect_client(server, client, true);

    return TCP_ERROR_NONE;
}

static void tcp_server_disconnect_client(tcp_server_t* server, tcp_internal_client_t* client, bool notify)
{
    if (!client || atomic_load(&client->marked_for_deletion)) {
        return;
    }

    /* Mark client for deletion to prevent race conditions */
    atomic_store(&client->marked_for_deletion, true);

    TCP_LOG_DEBUG("Disconnecting client %u", client->client_id);

    /* Remove from epoll */
    tcp_epoll_remove(server->epoll_fd, client->socket_fd);

    /* Close socket */
    tcp_socket_close(client->socket_fd);
    client->socket_fd = -1;

    /* Update state */
    client->state = TCP_CLIENT_STATE_DISCONNECTED;

    /* Update statistics */
    tcp_update_server_stats_disconnected(server);

    /* Submit disconnection event if requested */
    if (notify) {
        tcp_submit_client_disconnected_event(server, client);
    }

    /* Remove client from map and clean up */
    tcp_internal_client_t* removed_client = tcp_client_map_remove(server->clients, client->client_id);
    if (removed_client) {
        /* Clean up client resources */
        if (removed_client->rx_buffer) {
            tcp_buffer_destroy(removed_client->rx_buffer);
        }
        if (removed_client->tx_buffer) {
            tcp_buffer_destroy(removed_client->tx_buffer);
        }
        pthread_mutex_destroy(&removed_client->mutex);
        free(removed_client);
    }
}

/* Event submission helpers */
static void tcp_submit_client_disconnected_event(tcp_server_t* server, tcp_internal_client_t* client)
{
    tcp_event_t event;
    memset(&event, 0, sizeof(event));
    
    event.type = TCP_EVENT_CLIENT_DISCONNECTED;
    event.server_event.server = server;
    event.server_event.client_info = client->info;

    tcp_error_code_t err = tcp_thread_pool_submit(server->callback_pool, &event);
    if (err != TCP_ERROR_NONE) {
        TCP_LOG_WARN("Failed to submit client disconnected event: %s", tcp_error_to_string(err));
    }
}

static void tcp_submit_data_received_event(tcp_server_t* server, tcp_internal_client_t* client, 
                                           const char* data, size_t len)
{
    tcp_event_t event;
    memset(&event, 0, sizeof(event));
    
    /* Allocate copy of data */
    char* data_copy = malloc(len);
    if (!data_copy) {
        TCP_LOG_ERROR("Failed to allocate data copy for event");
        return;
    }
    memcpy(data_copy, data, len);
    
    event.type = TCP_EVENT_DATA_RECEIVED;
    event.data_event.server = server;
    event.data_event.client_info = client->info;
    event.data_event.data = data_copy;
    event.data_event.data_len = len;

    tcp_error_code_t err = tcp_thread_pool_submit(server->callback_pool, &event);
    if (err != TCP_ERROR_NONE) {
        TCP_LOG_WARN("Failed to submit data received event: %s", tcp_error_to_string(err));
        free(data_copy);
    }
}

static void tcp_submit_error_event(tcp_server_t* server, tcp_internal_client_t* client,
                                   tcp_error_code_t error_code, const char* error_msg)
{
    if (!server->on_error) {
        return;
    }

    tcp_event_t event;
    memset(&event, 0, sizeof(event));
    
    /* Allocate copy of error message */
    char* msg_copy = error_msg ? strdup(error_msg) : NULL;
    
    event.type = TCP_EVENT_ERROR;
    event.error_event.server = server;
    event.error_event.client_info = client ? client->info : (tcp_client_info_t){0};
    event.error_event.error_code = error_code;
    event.error_event.error_msg = msg_copy;

    tcp_error_code_t err = tcp_thread_pool_submit(server->callback_pool, &event);
    if (err != TCP_ERROR_NONE) {
        TCP_LOG_WARN("Failed to submit error event: %s", tcp_error_to_string(err));
        free(msg_copy);
    }
}

/* Statistics update helpers */
static void tcp_update_server_stats_disconnected(tcp_server_t* server)
{
    pthread_mutex_lock(&server->stats_mutex);
    if (server->stats.current_connections > 0) {
        server->stats.current_connections--;
    }
    pthread_mutex_unlock(&server->stats_mutex);
}

static void tcp_update_server_stats_bytes_received(tcp_server_t* server, size_t bytes)
{
    pthread_mutex_lock(&server->stats_mutex);
    server->stats.total_bytes_received += bytes;
    pthread_mutex_unlock(&server->stats_mutex);
}

static void tcp_update_server_stats_bytes_sent(tcp_server_t* server, size_t bytes)
{
    pthread_mutex_lock(&server->stats_mutex);
    server->stats.total_bytes_sent += bytes;
    pthread_mutex_unlock(&server->stats_mutex);
}
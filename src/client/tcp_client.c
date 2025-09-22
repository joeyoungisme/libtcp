#include "tcp_internal.h"
#include "tcp_buffer.h"
#include "tcp_socket_utils.h"
#include "tcp_epoll.h"
#include "tcp_thread_pool.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

/* Forward declarations for internal functions */
static void* tcp_client_io_thread(void* arg);
static tcp_error_code_t tcp_client_handle_connect(tcp_client_t* client);
static tcp_error_code_t tcp_client_handle_read(tcp_client_t* client);
static tcp_error_code_t tcp_client_handle_write(tcp_client_t* client);
static void tcp_client_set_state(tcp_client_t* client, tcp_client_state_t new_state);
static void tcp_submit_client_event(tcp_client_t* client, tcp_event_type_t event_type, 
                                    const char* data, size_t len, 
                                    tcp_error_code_t error_code, const char* error_msg);

tcp_client_t* tcp_client_create(const tcp_client_config_t* config)
{
    tcp_client_t* client = calloc(1, sizeof(tcp_client_t));
    if (!client) {
        TCP_LOG_ERROR("Failed to allocate client structure");
        return NULL;
    }

    /* Initialize configuration */
    client->config = config ? *config : tcp_client_config_default();
    
    /* Initialize state */
    client->socket_fd = -1;
    client->epoll_fd = -1;
    client->state = TCP_CLIENT_STATE_DISCONNECTED;
    
    /* Initialize synchronization */
    if (pthread_mutex_init(&client->mutex, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize client mutex");
        free(client);
        return NULL;
    }
    
    if (pthread_cond_init(&client->state_cond, NULL) != 0) {
        TCP_LOG_ERROR("Failed to initialize client condition variable");
        pthread_mutex_destroy(&client->mutex);
        free(client);
        return NULL;
    }

    /* Create buffers */
    client->rx_buffer = tcp_buffer_create(client->config.rx_buffer_size);
    client->tx_buffer = tcp_buffer_create(client->config.tx_buffer_size);
    if (!client->rx_buffer || !client->tx_buffer) {
        TCP_LOG_ERROR("Failed to create client buffers");
        if (client->rx_buffer) tcp_buffer_destroy(client->rx_buffer);
        if (client->tx_buffer) tcp_buffer_destroy(client->tx_buffer);
        pthread_cond_destroy(&client->state_cond);
        pthread_mutex_destroy(&client->mutex);
        free(client);
        return NULL;
    }

    TCP_LOG_INFO("TCP client created");
    return client;
}

void tcp_client_destroy(tcp_client_t* client)
{
    if (!client) {
        return;
    }

    TCP_LOG_INFO("Destroying TCP client");

    /* Disconnect if connected */
    if (client->state == TCP_CLIENT_STATE_CONNECTED || 
        client->state == TCP_CLIENT_STATE_CONNECTING) {
        tcp_client_disconnect(client);
    }

    /* Clean up resources */
    if (client->rx_buffer) {
        tcp_buffer_destroy(client->rx_buffer);
    }
    if (client->tx_buffer) {
        tcp_buffer_destroy(client->tx_buffer);
    }
    
    if (client->socket_fd != -1) {
        tcp_socket_close(client->socket_fd);
    }
    
    if (client->epoll_fd != -1) {
        tcp_epoll_close(client->epoll_fd);
    }

    pthread_cond_destroy(&client->state_cond);
    pthread_mutex_destroy(&client->mutex);
    
    free(client);
}

tcp_error_code_t tcp_client_connect(tcp_client_t* client,
                                    const char* address, uint16_t port, bool is_ipv6,
                                    tcp_client_on_connected_t on_connected,
                                    tcp_client_on_data_t on_data,
                                    tcp_client_on_disconnected_t on_disconnected,
                                    tcp_client_on_error_t on_error)
{
    if (!client || !address || !on_connected || !on_data || !on_disconnected) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&client->mutex);

    if (client->state != TCP_CLIENT_STATE_DISCONNECTED) {
        pthread_mutex_unlock(&client->mutex);
        return TCP_ERROR_INVALID_STATE;
    }

    /* Set callbacks */
    client->on_connected = on_connected;
    client->on_data = on_data;
    client->on_disconnected = on_disconnected;
    client->on_error = on_error;

    /* Create socket */
    client->socket_fd = tcp_socket_create_client(is_ipv6);
    if (client->socket_fd == -1) {
        pthread_mutex_unlock(&client->mutex);
        return TCP_ERROR_INSUFFICIENT_RESOURCES;
    }

    client->is_ipv6 = is_ipv6;

    /* Set socket options */
    tcp_socket_set_options(client->socket_fd, client->config.keepalive_interval_sec);

    /* Create epoll instance */
    client->epoll_fd = tcp_epoll_create();
    if (client->epoll_fd == -1) {
        tcp_socket_close(client->socket_fd);
        client->socket_fd = -1;
        pthread_mutex_unlock(&client->mutex);
        return TCP_ERROR_INSUFFICIENT_RESOURCES;
    }

    /* Add socket to epoll with connect events */
    tcp_error_code_t err = tcp_epoll_add(client->epoll_fd, client->socket_fd, 
                                         EPOLLOUT | EPOLLET, client);
    if (err != TCP_ERROR_NONE) {
        tcp_epoll_close(client->epoll_fd);
        client->epoll_fd = -1;
        tcp_socket_close(client->socket_fd);
        client->socket_fd = -1;
        pthread_mutex_unlock(&client->mutex);
        return err;
    }

    /* Start connection */
    err = tcp_socket_connect(client->socket_fd, address, port, is_ipv6);
    if (err != TCP_ERROR_NONE && err != TCP_ERROR_CONNECTION_REFUSED) {
        /* Connection failed immediately (not EINPROGRESS) */
        tcp_epoll_close(client->epoll_fd);
        client->epoll_fd = -1;
        tcp_socket_close(client->socket_fd);
        client->socket_fd = -1;
        pthread_mutex_unlock(&client->mutex);
        return err;
    }

    /* Set state to connecting */
    tcp_client_set_state(client, TCP_CLIENT_STATE_CONNECTING);

    /* Start I/O thread */
    if (pthread_create(&client->io_thread, NULL, tcp_client_io_thread, client) != 0) {
        tcp_client_set_state(client, TCP_CLIENT_STATE_DISCONNECTED);
        tcp_epoll_close(client->epoll_fd);
        client->epoll_fd = -1;
        tcp_socket_close(client->socket_fd);
        client->socket_fd = -1;
        pthread_mutex_unlock(&client->mutex);
        return TCP_ERROR_INSUFFICIENT_RESOURCES;
    }

    pthread_mutex_unlock(&client->mutex);

    TCP_LOG_INFO("Client connecting to %s:%d (IPv%d)", address, port, is_ipv6 ? 6 : 4);
    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_client_disconnect(tcp_client_t* client)
{
    if (!client) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&client->mutex);
    
    if (client->state == TCP_CLIENT_STATE_DISCONNECTED) {
        pthread_mutex_unlock(&client->mutex);
        return TCP_ERROR_INVALID_STATE;
    }

    /* Set state to disconnecting */
    tcp_client_set_state(client, TCP_CLIENT_STATE_DISCONNECTING);
    
    pthread_mutex_unlock(&client->mutex);

    /* Wait for I/O thread to finish */
    pthread_join(client->io_thread, NULL);
    
    TCP_LOG_INFO("TCP client disconnected");
    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_client_send(tcp_client_t* client, const char* data, size_t len)
{
    if (!client || !data || len == 0) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    pthread_mutex_lock(&client->mutex);

    if (client->state != TCP_CLIENT_STATE_CONNECTED) {
        pthread_mutex_unlock(&client->mutex);
        return TCP_ERROR_INVALID_STATE;
    }

    /* Try to write data to send buffer */
    size_t bytes_written = tcp_buffer_write(client->tx_buffer, data, len);
    if (bytes_written < len) {
        pthread_mutex_unlock(&client->mutex);
        TCP_LOG_WARN("Client send buffer full");
        return TCP_ERROR_WRITE_BUFFER_FULL;
    }

    /* Modify epoll to include EPOLLOUT */
    tcp_epoll_modify(client->epoll_fd, client->socket_fd, 
                     EPOLLIN | EPOLLOUT | EPOLLET, client);

    pthread_mutex_unlock(&client->mutex);

    TCP_LOG_DEBUG("Queued %zu bytes for sending", len);
    return TCP_ERROR_NONE;
}

bool tcp_client_is_connected(tcp_client_t* client)
{
    if (!client) {
        return false;
    }

    pthread_mutex_lock(&client->mutex);
    bool connected = (client->state == TCP_CLIENT_STATE_CONNECTED);
    pthread_mutex_unlock(&client->mutex);

    return connected;
}

/* Internal I/O thread */
static void* tcp_client_io_thread(void* arg)
{
    tcp_client_t* client = (tcp_client_t*)arg;
    struct epoll_event events[TCP_MAX_EVENTS];
    bool first_connect_event = true;

    TCP_LOG_DEBUG("Client I/O thread started");

    while (client->state != TCP_CLIENT_STATE_DISCONNECTED) {
        int event_count = tcp_epoll_wait(client->epoll_fd, events, TCP_MAX_EVENTS, 100);
        
        if (event_count == -1) {
            if (errno == EINTR) {
                continue;
            }
            TCP_LOG_ERROR("Client epoll_wait failed: %s", strerror(errno));
            break;
        }

        for (int i = 0; i < event_count; i++) {
            uint32_t event_flags = events[i].events;

            /* Handle error conditions */
            if (event_flags & (EPOLLERR | EPOLLHUP)) {
                TCP_LOG_INFO("Client connection error/hangup (events: 0x%x)", event_flags);
                tcp_submit_client_event(client, TCP_EVENT_CLIENT_ERROR_CB, NULL, 0,
                                        TCP_ERROR_CONNECTION_RESET, "Connection error");
                goto disconnect;
            }

            /* Handle connection establishment */
            if (client->state == TCP_CLIENT_STATE_CONNECTING && 
                (event_flags & EPOLLOUT) && first_connect_event) {
                first_connect_event = false;
                
                if (tcp_client_handle_connect(client) != TCP_ERROR_NONE) {
                    goto disconnect;
                }
                continue;
            }

            /* Handle read events */
            if (event_flags & EPOLLIN) {
                if (tcp_client_handle_read(client) != TCP_ERROR_NONE) {
                    goto disconnect;
                }
            }

            /* Handle write events */
            if (event_flags & EPOLLOUT) {
                if (tcp_client_handle_write(client) != TCP_ERROR_NONE) {
                    goto disconnect;
                }
            }
        }

        /* Check if we should disconnect */
        pthread_mutex_lock(&client->mutex);
        if (client->state == TCP_CLIENT_STATE_DISCONNECTING) {
            pthread_mutex_unlock(&client->mutex);
            break;
        }
        pthread_mutex_unlock(&client->mutex);
    }

disconnect:
    /* Clean up connection */
    pthread_mutex_lock(&client->mutex);
    
    if (client->socket_fd != -1) {
        tcp_socket_close(client->socket_fd);
        client->socket_fd = -1;
    }
    
    if (client->epoll_fd != -1) {
        tcp_epoll_close(client->epoll_fd);
        client->epoll_fd = -1;
    }

    tcp_client_state_t old_state = client->state;
    tcp_client_set_state(client, TCP_CLIENT_STATE_DISCONNECTED);
    
    pthread_mutex_unlock(&client->mutex);

    /* Submit disconnection event if we were connected */
    if (old_state == TCP_CLIENT_STATE_CONNECTED || 
        old_state == TCP_CLIENT_STATE_CONNECTING) {
        tcp_submit_client_event(client, TCP_EVENT_CLIENT_DISCONNECTED_CB, NULL, 0, 
                                TCP_ERROR_NONE, NULL);
    }

    TCP_LOG_DEBUG("Client I/O thread finished");
    return NULL;
}

static tcp_error_code_t tcp_client_handle_connect(tcp_client_t* client)
{
    /* Check connection result */
    int error = 0;
    socklen_t error_len = sizeof(error);
    
    if (getsockopt(client->socket_fd, SOL_SOCKET, SO_ERROR, &error, &error_len) == -1) {
        TCP_LOG_ERROR("Failed to get socket error: %s", strerror(errno));
        return TCP_ERROR_CONNECTION_REFUSED;
    }

    if (error != 0) {
        TCP_LOG_ERROR("Connection failed: %s", strerror(error));
        tcp_submit_client_event(client, TCP_EVENT_CLIENT_ERROR_CB, NULL, 0,
                                TCP_ERROR_CONNECTION_REFUSED, strerror(error));
        return TCP_ERROR_CONNECTION_REFUSED;
    }

    /* Connection successful */
    pthread_mutex_lock(&client->mutex);
    tcp_client_set_state(client, TCP_CLIENT_STATE_CONNECTED);
    
    /* Change epoll events to read/write */
    tcp_epoll_modify(client->epoll_fd, client->socket_fd, EPOLLIN | EPOLLET, client);
    
    pthread_mutex_unlock(&client->mutex);

    TCP_LOG_INFO("Client connected successfully");
    tcp_submit_client_event(client, TCP_EVENT_CLIENT_CONNECTED_CB, NULL, 0, 
                            TCP_ERROR_NONE, NULL);

    return TCP_ERROR_NONE;
}

static tcp_error_code_t tcp_client_handle_read(tcp_client_t* client)
{
    char temp_buffer[8192];
    ssize_t bytes_read;

    while (true) {
        bytes_read = tcp_socket_read(client->socket_fd, temp_buffer, sizeof(temp_buffer));
        
        if (bytes_read > 0) {
            /* Data received */
            size_t bytes_written = tcp_buffer_write(client->rx_buffer, temp_buffer, bytes_read);
            if (bytes_written < (size_t)bytes_read) {
                TCP_LOG_WARN("Client receive buffer full, dropping %zd bytes", 
                             bytes_read - bytes_written);
            }

            /* Process complete data packets */
            while (tcp_buffer_get_available(client->rx_buffer) > 0) {
                char data_buffer[4096];
                size_t available = tcp_buffer_peek(client->rx_buffer, data_buffer, sizeof(data_buffer));
                
                if (available > 0) {
                    /* For now, we treat each read as a complete message */
                    tcp_buffer_consume(client->rx_buffer, available);
                    tcp_submit_client_event(client, TCP_EVENT_CLIENT_DATA_CB, 
                                            data_buffer, available, TCP_ERROR_NONE, NULL);
                } else {
                    break;
                }
            }

        } else if (bytes_read == 0) {
            /* Connection closed by server */
            TCP_LOG_INFO("Server closed connection");
            return TCP_ERROR_CONNECTION_RESET;
            
        } else {
            /* Error or would block */
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* No more data available */
                break;
            } else {
                TCP_LOG_ERROR("Client read error: %s", strerror(errno));
                tcp_submit_client_event(client, TCP_EVENT_CLIENT_ERROR_CB, NULL, 0,
                                        TCP_ERROR_READ_FAILED, strerror(errno));
                return TCP_ERROR_READ_FAILED;
            }
        }
    }

    return TCP_ERROR_NONE;
}

static tcp_error_code_t tcp_client_handle_write(tcp_client_t* client)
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
            
        } else if (bytes_written == 0) {
            /* Should not happen with TCP */
            break;
            
        } else {
            /* Error or would block */
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                /* Socket buffer full, will try again later */
                break;
            } else {
                TCP_LOG_ERROR("Client write error: %s", strerror(errno));
                tcp_submit_client_event(client, TCP_EVENT_CLIENT_ERROR_CB, NULL, 0,
                                        TCP_ERROR_WRITE_FAILED, strerror(errno));
                return TCP_ERROR_WRITE_FAILED;
            }
        }
    }

    /* If send buffer is empty, remove EPOLLOUT interest */
    if (tcp_buffer_get_available(client->tx_buffer) == 0) {
        tcp_epoll_modify(client->epoll_fd, client->socket_fd, EPOLLIN | EPOLLET, client);
    }

    return TCP_ERROR_NONE;
}

static void tcp_client_set_state(tcp_client_t* client, tcp_client_state_t new_state)
{
    client->state = new_state;
    pthread_cond_broadcast(&client->state_cond);
}

static void tcp_submit_client_event(tcp_client_t* client, tcp_event_type_t event_type, 
                                    const char* data, size_t len, 
                                    tcp_error_code_t error_code, const char* error_msg)
{
    tcp_event_t event;
    memset(&event, 0, sizeof(event));
    
    event.type = event_type;

    switch (event_type) {
        case TCP_EVENT_CLIENT_CONNECTED_CB:
        case TCP_EVENT_CLIENT_DISCONNECTED_CB:
            event.client_event.client = client;
            break;

        case TCP_EVENT_CLIENT_DATA_CB:
            if (data && len > 0) {
                char* data_copy = malloc(len);
                if (data_copy) {
                    memcpy(data_copy, data, len);
                    event.client_data_event.client = client;
                    event.client_data_event.data = data_copy;
                    event.client_data_event.data_len = len;
                } else {
                    TCP_LOG_ERROR("Failed to allocate data copy for client event");
                    return;
                }
            }
            break;

        case TCP_EVENT_CLIENT_ERROR_CB:
            event.client_error_event.client = client;
            event.client_error_event.error_code = error_code;
            event.client_error_event.error_msg = error_msg ? strdup(error_msg) : NULL;
            break;

        default:
            TCP_LOG_WARN("Unknown client event type: %d", event_type);
            return;
    }

    /* For client, we call callbacks directly since we don't have a thread pool */
    /* In a real implementation, you might want to use a simple callback queue */
    switch (event_type) {
        case TCP_EVENT_CLIENT_CONNECTED_CB:
            if (client->on_connected) {
                client->on_connected(client);
            }
            break;

        case TCP_EVENT_CLIENT_DISCONNECTED_CB:
            if (client->on_disconnected) {
                client->on_disconnected(client);
            }
            break;

        case TCP_EVENT_CLIENT_DATA_CB:
            if (client->on_data && event.client_data_event.data) {
                client->on_data(client, event.client_data_event.data, event.client_data_event.data_len);
                free(event.client_data_event.data);
            }
            break;

        case TCP_EVENT_CLIENT_ERROR_CB:
            if (client->on_error) {
                client->on_error(client, error_code, 
                                 event.client_error_event.error_msg ? event.client_error_event.error_msg : "");
            }
            if (event.client_error_event.error_msg) {
                free(event.client_error_event.error_msg);
            }
            break;

        default:
            break;
    }
}
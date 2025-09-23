#include "libtcp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

static volatile sig_atomic_t running = 1;

void signal_handler(int sig) {
    (void)sig;
    running = 0;
    printf("\nShutting down...\n");
}

void on_client_connected(tcp_server_t* server, tcp_client_info_t* client_info) {
    (void)server;
    printf("Client %u connected\n", client_info->client_id);
}

void on_client_disconnected(tcp_server_t* server, tcp_client_info_t* client_info) {
    (void)server;
    printf("Client %u disconnected\n", client_info->client_id);
}

void on_data_received(tcp_server_t* server, tcp_client_info_t* client_info, 
                     const char* data, size_t len) {
    printf("Received from client %u: %.*s\n", client_info->client_id, (int)len, data);
    
    // Echo the data back
    tcp_server_send(server, client_info->client_id, data, len);
}

void on_server_error(tcp_server_t* server, tcp_client_info_t* client_info,
                    tcp_error_code_t error_code, const char* error_msg) {
    (void)server;
    if (client_info) {
        printf("Error for client %u: %s (%s)\n", 
               client_info->client_id, tcp_error_to_string(error_code), error_msg);
    } else {
        printf("Server error: %s (%s)\n", tcp_error_to_string(error_code), error_msg);
    }
}

int main(void) {
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    
    printf("Simple TCP Echo Server Example\n");
    printf("==============================\n");
    
    // Create server with default configuration
    tcp_server_config_t config = tcp_server_config_default();
    tcp_server_t* server = tcp_server_create(&config);
    
    if (!server) {
        printf("Failed to create server\n");
        return 1;
    }
    
    // Bind to localhost:8080
    tcp_error_code_t err = tcp_server_bind(server, "127.0.0.1", 8080, false);
    if (err != TCP_ERROR_NONE) {
        printf("Failed to bind server: %s\n", tcp_error_to_string(err));
        tcp_server_destroy(server);
        return 1;
    }
    
    // Start the server
    err = tcp_server_start(server, on_client_connected, on_client_disconnected,
                          on_data_received, on_server_error);
    if (err != TCP_ERROR_NONE) {
        printf("Failed to start server: %s\n", tcp_error_to_string(err));
        tcp_server_destroy(server);
        return 1;
    }
    
    printf("Server started on 127.0.0.1:8080\n");
    printf("Connect with: telnet 127.0.0.1 8080\n");
    printf("Press Ctrl+C to stop\n\n");
    
    // Main loop
    while (running) {
        sleep(1);
    }
    
    // Cleanup
    tcp_server_stop(server);
    tcp_server_destroy(server);
    
    printf("Server stopped\n");
    return 0;
}
#include "libtcp.h"
#include "tcp_socket_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <getopt.h>
#include <pthread.h>

/* Global configuration and state */
typedef struct {
    /* Mode selection */
    bool run_server;
    bool run_client;
    
    /* Network settings */
    char* bind_addr;
    char* server_addr;
    uint16_t port;
    bool use_ipv6;
    
    /* Server settings */
    int max_connections;
    int thread_pool_size;
    int epoll_timeout_ms;
    int rx_buffer_size;
    int tx_buffer_size;
    int keepalive_interval;
    
    /* Client settings */
    int client_count;
    int send_interval_ms;
    char* test_message;
    size_t test_message_len;
    
    /* Runtime settings */
    int run_duration_sec;
    tcp_log_level_t log_level;
    bool echo_mode;
    bool stats_enabled;
    int stats_interval_sec;
    
} tester_config_t;

/* Global state */
static volatile sig_atomic_t g_running = 1;
static tester_config_t g_config = {0};

/* Statistics tracking */
typedef struct {
    uint64_t messages_sent;
    uint64_t messages_received;
    uint64_t bytes_sent;
    uint64_t bytes_received;
    uint32_t connections_accepted;
    uint32_t connections_established;
    uint32_t connection_errors;
    time_t start_time;
} test_stats_t;

static test_stats_t g_stats = {0};
static pthread_mutex_t g_stats_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Signal handler for clean shutdown */
static void signal_handler(int sig)
{
    (void)sig;
    g_running = 0;
    printf("\nReceived signal, shutting down gracefully...\n");
}

/* Statistics helpers */
static void update_stats_sent(size_t bytes)
{
    pthread_mutex_lock(&g_stats_mutex);
    g_stats.messages_sent++;
    g_stats.bytes_sent += bytes;
    pthread_mutex_unlock(&g_stats_mutex);
}

static void update_stats_received(size_t bytes)
{
    pthread_mutex_lock(&g_stats_mutex);
    g_stats.messages_received++;
    g_stats.bytes_received += bytes;
    pthread_mutex_unlock(&g_stats_mutex);
}

static void update_stats_connection_accepted(void)
{
    pthread_mutex_lock(&g_stats_mutex);
    g_stats.connections_accepted++;
    pthread_mutex_unlock(&g_stats_mutex);
}

static void update_stats_connection_established(void)
{
    pthread_mutex_lock(&g_stats_mutex);
    g_stats.connections_established++;
    pthread_mutex_unlock(&g_stats_mutex);
}

static void update_stats_connection_error(void)
{
    pthread_mutex_lock(&g_stats_mutex);
    g_stats.connection_errors++;
    pthread_mutex_unlock(&g_stats_mutex);
}

static void print_stats(void)
{
    pthread_mutex_lock(&g_stats_mutex);
    time_t now = time(NULL);
    time_t elapsed = now - g_stats.start_time;
    
    printf("\n=== Test Statistics (Runtime: %ld seconds) ===\n", elapsed);
    printf("Messages sent:         %lu\n", g_stats.messages_sent);
    printf("Messages received:     %lu\n", g_stats.messages_received);
    printf("Bytes sent:            %lu\n", g_stats.bytes_sent);
    printf("Bytes received:        %lu\n", g_stats.bytes_received);
    printf("Connections accepted:  %u\n", g_stats.connections_accepted);
    printf("Connections established: %u\n", g_stats.connections_established);
    printf("Connection errors:     %u\n", g_stats.connection_errors);
    
    if (elapsed > 0) {
        printf("Send rate:             %.2f msg/sec\n", (double)g_stats.messages_sent / elapsed);
        printf("Receive rate:          %.2f msg/sec\n", (double)g_stats.messages_received / elapsed);
        printf("Send throughput:       %.2f KB/sec\n", (double)g_stats.bytes_sent / elapsed / 1024);
        printf("Receive throughput:    %.2f KB/sec\n", (double)g_stats.bytes_received / elapsed / 1024);
    }
    printf("================================================\n");
    
    pthread_mutex_unlock(&g_stats_mutex);
}

/* Server callback implementations */
static void on_server_client_connected(tcp_server_t* server, tcp_client_info_t* client_info)
{
    (void)server; /* Unused parameter */
    char addr_str[INET6_ADDRSTRLEN];
    
    update_stats_connection_accepted();
    
    if (tcp_socket_addr_to_string((struct sockaddr*)&client_info->remote_addr,
                                  client_info->remote_addr_len,
                                  addr_str, sizeof(addr_str)) == TCP_ERROR_NONE) {
        uint16_t port = tcp_socket_get_port((struct sockaddr*)&client_info->remote_addr, 
                                            client_info->remote_addr_len);
        printf("[SERVER] Client %u connected from %s:%u (IPv%d)\n", 
               client_info->client_id, addr_str, port, client_info->is_ipv6 ? 6 : 4);
    } else {
        printf("[SERVER] Client %u connected\n", client_info->client_id);
    }
}

static void on_server_client_disconnected(tcp_server_t* server, tcp_client_info_t* client_info)
{
    (void)server; /* Unused parameter */
    printf("[SERVER] Client %u disconnected (RX: %lu bytes, TX: %lu bytes, Duration: %ld sec)\n", 
           client_info->client_id, client_info->bytes_received, client_info->bytes_sent,
           time(NULL) - client_info->connected_time);
}

static void on_server_data_received(tcp_server_t* server, tcp_client_info_t* client_info,
                                  const char* data, size_t len)
{
    update_stats_received(len);
    
    printf("[SERVER] Received %zu bytes from client %u: '%.*s'\n", 
           len, client_info->client_id, (int)len, data);
    
    if (g_config.echo_mode) {
        /* Echo back to client */
        tcp_error_code_t err = tcp_server_send(server, client_info->client_id, data, len);
        if (err == TCP_ERROR_NONE) {
            update_stats_sent(len);
            printf("[SERVER] Echoed %zu bytes back to client %u\n", len, client_info->client_id);
        } else {
            printf("[SERVER] Failed to echo to client %u: %s\n", 
                   client_info->client_id, tcp_error_to_string(err));
        }
    } else {
        /* Send custom response */
        char response[256];
        int response_len = snprintf(response, sizeof(response), 
                                   "Server response to message #%lu", g_stats.messages_received);
        
        tcp_error_code_t err = tcp_server_send(server, client_info->client_id, response, response_len);
        if (err == TCP_ERROR_NONE) {
            update_stats_sent(response_len);
        } else {
            printf("[SERVER] Failed to send response to client %u: %s\n", 
                   client_info->client_id, tcp_error_to_string(err));
        }
    }
}

static void on_server_error(tcp_server_t* server, tcp_client_info_t* client_info,
                           tcp_error_code_t error_code, const char* error_msg)
{
    (void)server; /* Unused parameter */
    if (client_info) {
        printf("[SERVER] Error for client %u: %s (%s)\n",
               client_info->client_id, tcp_error_to_string(error_code), error_msg);
    } else {
        printf("[SERVER] Server error: %s (%s)\n", tcp_error_to_string(error_code), error_msg);
    }
}

/* Client callback implementations */
static void on_client_connected(tcp_client_t* client)
{
    update_stats_connection_established();
    printf("[CLIENT] Connected to server successfully\n");
    
    /* Send initial test message */
    if (g_config.test_message && g_config.test_message_len > 0) {
        tcp_error_code_t err = tcp_client_send(client, g_config.test_message, g_config.test_message_len);
        if (err == TCP_ERROR_NONE) {
            update_stats_sent(g_config.test_message_len);
            printf("[CLIENT] Sent initial message: '%s'\n", g_config.test_message);
        } else {
            printf("[CLIENT] Failed to send initial message: %s\n", tcp_error_to_string(err));
        }
    }
}

static void on_client_data_received(tcp_client_t* client, const char* data, size_t len)
{
    (void)client; /* Unused parameter */
    update_stats_received(len);
    printf("[CLIENT] Received %zu bytes: '%.*s'\n", len, (int)len, data);
}

static void on_client_disconnected(tcp_client_t* client)
{
    (void)client; /* Unused parameter */
    printf("[CLIENT] Disconnected from server\n");
}

static void on_client_error(tcp_client_t* client, tcp_error_code_t error_code, const char* error_msg)
{
    (void)client; /* Unused parameter */
    update_stats_connection_error();
    printf("[CLIENT] Error: %s (%s)\n", tcp_error_to_string(error_code), error_msg);
}

/* Server test function */
static int run_server_test(void)
{
    printf("\n=== Starting TCP Server Test ===\n");
    printf("Bind address: %s:%u (IPv%d)\n", g_config.bind_addr, g_config.port, g_config.use_ipv6 ? 6 : 4);
    printf("Max connections: %d\n", g_config.max_connections);
    printf("Thread pool size: %d\n", g_config.thread_pool_size);
    printf("RX buffer size: %d bytes\n", g_config.rx_buffer_size);
    printf("TX buffer size: %d bytes\n", g_config.tx_buffer_size);
    printf("Echo mode: %s\n", g_config.echo_mode ? "enabled" : "disabled");
    printf("=====================================\n\n");

    /* Create server configuration */
    tcp_server_config_t config = tcp_server_config_default();
    config.max_connections = g_config.max_connections;
    config.thread_pool_size = g_config.thread_pool_size;
    config.epoll_timeout_ms = g_config.epoll_timeout_ms;
    config.rx_buffer_size = g_config.rx_buffer_size;
    config.tx_buffer_size = g_config.tx_buffer_size;
    config.keepalive_interval_sec = g_config.keepalive_interval;

    /* Create server */
    tcp_server_t* server = tcp_server_create(&config);
    if (!server) {
        printf("Failed to create server\n");
        return -1;
    }

    /* Bind server */
    tcp_error_code_t err = tcp_server_bind(server, g_config.bind_addr, g_config.port, g_config.use_ipv6);
    if (err != TCP_ERROR_NONE) {
        printf("Failed to bind server: %s\n", tcp_error_to_string(err));
        tcp_server_destroy(server);
        return -1;
    }

    /* Start server */
    err = tcp_server_start(server, on_server_client_connected, on_server_client_disconnected,
                           on_server_data_received, on_server_error);
    if (err != TCP_ERROR_NONE) {
        printf("Failed to start server: %s\n", tcp_error_to_string(err));
        tcp_server_destroy(server);
        return -1;
    }

    printf("Server started successfully. Press Ctrl+C to stop.\n\n");

    /* Main server loop */
    time_t last_stats_time = time(NULL);
    while (g_running) {
        sleep(1);

        /* Print periodic statistics */
        if (g_config.stats_enabled) {
            time_t now = time(NULL);
            if (now - last_stats_time >= g_config.stats_interval_sec) {
                print_stats();
                
                /* Print server-specific stats */
                tcp_server_stats_t server_stats;
                if (tcp_server_get_stats(server, &server_stats) == TCP_ERROR_NONE) {
                    printf("Current connections: %u\n", server_stats.current_connections);
                    printf("Total connections: %lu\n", server_stats.total_connections);
                    printf("Accept errors: %u\n", server_stats.accept_errors);
                    printf("Send errors: %u\n", server_stats.send_errors);
                    printf("Receive errors: %u\n", server_stats.receive_errors);
                }
                
                last_stats_time = now;
            }
        }

        /* Check runtime limit */
        if (g_config.run_duration_sec > 0 && 
            (time(NULL) - g_stats.start_time) >= g_config.run_duration_sec) {
            printf("\nRuntime limit reached, stopping server...\n");
            break;
        }
    }

    /* Stop and clean up server */
    printf("\nStopping server...\n");
    tcp_server_stop(server);
    tcp_server_destroy(server);

    printf("Server test completed\n");
    return 0;
}

/* Client test function */
static int run_client_test(void)
{
    printf("\n=== Starting TCP Client Test ===\n");
    printf("Server address: %s:%u (IPv%d)\n", g_config.server_addr, g_config.port, g_config.use_ipv6 ? 6 : 4);
    printf("Client count: %d\n", g_config.client_count);
    printf("Send interval: %d ms\n", g_config.send_interval_ms);
    printf("Test message: '%s' (%zu bytes)\n", g_config.test_message, g_config.test_message_len);
    printf("RX buffer size: %d bytes\n", g_config.rx_buffer_size);
    printf("TX buffer size: %d bytes\n", g_config.tx_buffer_size);
    printf("=====================================\n\n");

    /* Create client configuration */
    tcp_client_config_t config = tcp_client_config_default();
    config.rx_buffer_size = g_config.rx_buffer_size;
    config.tx_buffer_size = g_config.tx_buffer_size;
    config.keepalive_interval_sec = g_config.keepalive_interval;

    /* For simplicity, we'll create just one client in this version */
    /* In a real stress test, you might want to create multiple clients */
    
    tcp_client_t* client = tcp_client_create(&config);
    if (!client) {
        printf("Failed to create client\n");
        return -1;
    }

    /* Connect to server */
    tcp_error_code_t err = tcp_client_connect(client, g_config.server_addr, g_config.port, g_config.use_ipv6,
                                              on_client_connected, on_client_data_received,
                                              on_client_disconnected, on_client_error);
    if (err != TCP_ERROR_NONE) {
        printf("Failed to connect to server: %s\n", tcp_error_to_string(err));
        tcp_client_destroy(client);
        return -1;
    }

    printf("Client connecting to server...\n");

    /* Wait for connection establishment */
    for (int i = 0; i < 10 && g_running; i++) {
        if (tcp_client_is_connected(client)) {
            break;
        }
        sleep(1);
    }

    if (!tcp_client_is_connected(client)) {
        printf("Failed to establish connection within timeout\n");
        tcp_client_destroy(client);
        return -1;
    }

    /* Main client loop - periodically send messages */
    time_t last_send_time = time(NULL);
    time_t last_stats_time = time(NULL);
    
    while (g_running && tcp_client_is_connected(client)) {
        time_t now = time(NULL);

        /* Send periodic messages */
        if (g_config.send_interval_ms > 0 && 
            (now - last_send_time) >= (g_config.send_interval_ms / 1000)) {
            
            char message[512];
            int msg_len = snprintf(message, sizeof(message), 
                                   "%s (seq: %lu, time: %ld)", 
                                   g_config.test_message, g_stats.messages_sent + 1, now);
            
            err = tcp_client_send(client, message, msg_len);
            if (err == TCP_ERROR_NONE) {
                update_stats_sent(msg_len);
                printf("[CLIENT] Sent message #%lu\n", g_stats.messages_sent);
            } else {
                printf("[CLIENT] Failed to send message: %s\n", tcp_error_to_string(err));
                if (err == TCP_ERROR_INVALID_STATE) {
                    break; /* Connection lost */
                }
            }
            
            last_send_time = now;
        }

        /* Print periodic statistics */
        if (g_config.stats_enabled && 
            (now - last_stats_time) >= g_config.stats_interval_sec) {
            print_stats();
            last_stats_time = now;
        }

        /* Check runtime limit */
        if (g_config.run_duration_sec > 0 && 
            (now - g_stats.start_time) >= g_config.run_duration_sec) {
            printf("\nRuntime limit reached, stopping client...\n");
            break;
        }

        usleep(100000); /* 100ms sleep */
    }

    /* Disconnect and clean up */
    printf("\nDisconnecting client...\n");
    tcp_client_disconnect(client);
    tcp_client_destroy(client);

    printf("Client test completed\n");
    return 0;
}

/* Configuration and help functions */
static void print_usage(const char* program_name)
{
    printf("libtcp Tester v%s - TCP Server/Client Test Tool\n\n", tcp_get_version());
    
    printf("USAGE:\n");
    printf("  %s --server [OPTIONS]    Run as TCP server\n", program_name);
    printf("  %s --client [OPTIONS]    Run as TCP client\n", program_name);
    printf("  %s --both [OPTIONS]      Run both server and client (for demo)\n\n", program_name);
    
    printf("NETWORK OPTIONS:\n");
    printf("  -b, --bind-addr ADDR     Server bind address (default: 0.0.0.0)\n");
    printf("  -s, --server-addr ADDR   Server address for client (default: 127.0.0.1)\n");
    printf("  -p, --port PORT          TCP port number (default: 8080)\n");
    printf("  -6, --ipv6               Use IPv6 instead of IPv4\n\n");
    
    printf("SERVER OPTIONS:\n");
    printf("  -m, --max-connections N  Maximum concurrent connections (default: 100)\n");
    printf("  -t, --threads N          Thread pool size (default: 4)\n");
    printf("  -e, --echo               Enable echo mode (echo back received data)\n\n");
    
    printf("CLIENT OPTIONS:\n");
    printf("  -c, --clients N          Number of client connections (default: 1)\n");
    printf("  -i, --interval MS        Send interval in milliseconds (default: 1000)\n");
    printf("  -M, --message TEXT       Test message to send (default: 'Hello from client')\n\n");
    
    printf("BUFFER OPTIONS:\n");
    printf("  --rx-buffer SIZE         Receive buffer size in bytes (default: 4096)\n");
    printf("  --tx-buffer SIZE         Transmit buffer size in bytes (default: 2048)\n");
    printf("  --keepalive SEC          Keepalive interval in seconds (default: 60)\n");
    printf("  --epoll-timeout MS       Epoll timeout in milliseconds (default: 100)\n\n");
    
    printf("RUNTIME OPTIONS:\n");
    printf("  -d, --duration SEC       Test duration in seconds (default: unlimited)\n");
    printf("  -l, --log-level LEVEL    Log level: error|warn|info|debug (default: info)\n");
    printf("  --stats                  Enable periodic statistics output\n");
    printf("  --stats-interval SEC     Statistics print interval (default: 10)\n\n");
    
    printf("OTHER OPTIONS:\n");
    printf("  -h, --help               Show this help message\n");
    printf("  -v, --version            Show version information\n\n");
    
    printf("EXAMPLES:\n");
    printf("  # Start a server on port 8080 with echo mode:\n");
    printf("  %s --server --port 8080 --echo --stats\n\n", program_name);
    
    printf("  # Connect a client to localhost:8080:\n");
    printf("  %s --client --server-addr 127.0.0.1 --port 8080 --interval 500\n\n", program_name);
    
    printf("  # Run IPv6 server:\n");
    printf("  %s --server --ipv6 --bind-addr :: --port 9090\n\n", program_name);
    
    printf("  # Stress test with custom settings:\n");
    printf("  %s --server --max-connections 1000 --threads 8 --rx-buffer 8192\n\n", program_name);
}

static void set_default_config(void)
{
    g_config.bind_addr = strdup("0.0.0.0");
    g_config.server_addr = strdup("127.0.0.1");
    g_config.port = 8080;
    g_config.use_ipv6 = false;
    
    g_config.max_connections = 100;
    g_config.thread_pool_size = 4;
    g_config.epoll_timeout_ms = 100;
    g_config.rx_buffer_size = 4096;
    g_config.tx_buffer_size = 2048;
    g_config.keepalive_interval = 60;
    
    g_config.client_count = 1;
    g_config.send_interval_ms = 1000;
    g_config.test_message = strdup("Hello from client");
    g_config.test_message_len = strlen(g_config.test_message);
    
    g_config.run_duration_sec = 0; /* Unlimited */
    g_config.log_level = TCP_LOG_LEVEL_INFO;
    g_config.echo_mode = false;
    g_config.stats_enabled = false;
    g_config.stats_interval_sec = 10;
}

static tcp_log_level_t parse_log_level(const char* level_str)
{
    if (strcasecmp(level_str, "error") == 0) {
        return TCP_LOG_LEVEL_ERROR;
    } else if (strcasecmp(level_str, "warn") == 0) {
        return TCP_LOG_LEVEL_WARN;
    } else if (strcasecmp(level_str, "info") == 0) {
        return TCP_LOG_LEVEL_INFO;
    } else if (strcasecmp(level_str, "debug") == 0) {
        return TCP_LOG_LEVEL_DEBUG;
    } else {
        printf("Invalid log level: %s\n", level_str);
        return TCP_LOG_LEVEL_INFO;
    }
}

static int parse_arguments(int argc, char* argv[])
{
    static struct option long_options[] = {
        {"server", no_argument, 0, 0},
        {"client", no_argument, 0, 1},
        {"both", no_argument, 0, 2},
        {"bind-addr", required_argument, 0, 'b'},
        {"server-addr", required_argument, 0, 's'},
        {"port", required_argument, 0, 'p'},
        {"ipv6", no_argument, 0, '6'},
        {"max-connections", required_argument, 0, 'm'},
        {"threads", required_argument, 0, 't'},
        {"echo", no_argument, 0, 'e'},
        {"clients", required_argument, 0, 'c'},
        {"interval", required_argument, 0, 'i'},
        {"message", required_argument, 0, 'M'},
        {"rx-buffer", required_argument, 0, 3},
        {"tx-buffer", required_argument, 0, 4},
        {"keepalive", required_argument, 0, 5},
        {"epoll-timeout", required_argument, 0, 6},
        {"duration", required_argument, 0, 'd'},
        {"log-level", required_argument, 0, 'l'},
        {"stats", no_argument, 0, 7},
        {"stats-interval", required_argument, 0, 8},
        {"help", no_argument, 0, 'h'},
        {"version", no_argument, 0, 'v'},
        {0, 0, 0, 0}
    };

    int option_index = 0;
    int c;

    while ((c = getopt_long(argc, argv, "b:s:p:6m:t:ec:i:M:d:l:hv", long_options, &option_index)) != -1) {
        switch (c) {
            case 0: /* --server */
                g_config.run_server = true;
                break;
            case 1: /* --client */
                g_config.run_client = true;
                break;
            case 2: /* --both */
                g_config.run_server = true;
                g_config.run_client = true;
                break;
            case 'b':
                free(g_config.bind_addr);
                g_config.bind_addr = strdup(optarg);
                break;
            case 's':
                free(g_config.server_addr);
                g_config.server_addr = strdup(optarg);
                break;
            case 'p':
                g_config.port = atoi(optarg);
                break;
            case '6':
                g_config.use_ipv6 = true;
                if (strcmp(g_config.bind_addr, "0.0.0.0") == 0) {
                    free(g_config.bind_addr);
                    g_config.bind_addr = strdup("::");
                }
                if (strcmp(g_config.server_addr, "127.0.0.1") == 0) {
                    free(g_config.server_addr);
                    g_config.server_addr = strdup("::1");
                }
                break;
            case 'm':
                g_config.max_connections = atoi(optarg);
                break;
            case 't':
                g_config.thread_pool_size = atoi(optarg);
                break;
            case 'e':
                g_config.echo_mode = true;
                break;
            case 'c':
                g_config.client_count = atoi(optarg);
                break;
            case 'i':
                g_config.send_interval_ms = atoi(optarg);
                break;
            case 'M':
                free(g_config.test_message);
                g_config.test_message = strdup(optarg);
                g_config.test_message_len = strlen(g_config.test_message);
                break;
            case 3: /* --rx-buffer */
                g_config.rx_buffer_size = atoi(optarg);
                break;
            case 4: /* --tx-buffer */
                g_config.tx_buffer_size = atoi(optarg);
                break;
            case 5: /* --keepalive */
                g_config.keepalive_interval = atoi(optarg);
                break;
            case 6: /* --epoll-timeout */
                g_config.epoll_timeout_ms = atoi(optarg);
                break;
            case 'd':
                g_config.run_duration_sec = atoi(optarg);
                break;
            case 'l':
                g_config.log_level = parse_log_level(optarg);
                break;
            case 7: /* --stats */
                g_config.stats_enabled = true;
                break;
            case 8: /* --stats-interval */
                g_config.stats_interval_sec = atoi(optarg);
                break;
            case 'h':
                print_usage(argv[0]);
                return 1;
            case 'v':
                printf("libtcp Tester v%s\n", tcp_get_version());
                return 1;
            default:
                print_usage(argv[0]);
                return -1;
        }
    }

    /* Validate configuration */
    if (!g_config.run_server && !g_config.run_client) {
        printf("Error: Must specify --server, --client, or --both\n\n");
        print_usage(argv[0]);
        return -1;
    }

    return 0;
}

int main(int argc, char* argv[])
{
    /* Set default configuration */
    set_default_config();

    /* Parse command line arguments */
    int parse_result = parse_arguments(argc, argv);
    if (parse_result != 0) {
        return parse_result > 0 ? 0 : 1;
    }

    /* Set log level */
    tcp_set_log_level(g_config.log_level);

    /* Install signal handlers */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGPIPE, SIG_IGN);

    /* Initialize statistics */
    g_stats.start_time = time(NULL);

    printf("libtcp Tester v%s\n", tcp_get_version());
    printf("Started at: %s", ctime(&g_stats.start_time));

    int result = 0;

    /* Run server test */
    if (g_config.run_server) {
        result = run_server_test();
        if (result != 0) {
            goto cleanup;
        }
    }

    /* Run client test */
    if (g_config.run_client) {
        /* If we also ran server, give it time to start */
        if (g_config.run_server) {
            printf("\nWaiting 2 seconds for server to start...\n");
            sleep(2);
        }
        
        result = run_client_test();
        if (result != 0) {
            goto cleanup;
        }
    }

    /* Print final statistics */
    if (g_config.stats_enabled || g_stats.messages_sent > 0 || g_stats.messages_received > 0) {
        print_stats();
    }

cleanup:
    /* Clean up allocated memory */
    free(g_config.bind_addr);
    free(g_config.server_addr);
    free(g_config.test_message);

    printf("\nTest completed with result: %d\n", result);
    return result;
}
# libtcp - High-Performance TCP Server/Client Library

A production-ready TCP library in C11 with support for IPv4/IPv6, non-blocking I/O, thread pools, and callback-based architecture.

## Features

- **Dual-stack networking**: IPv4 and IPv6 support
- **High performance**: epoll-based event-driven I/O with edge-triggered mode
- **Thread safety**: Atomic operations and proper synchronization
- **Callback-based API**: Event-driven programming model
- **Connection management**: Support for up to 1000 concurrent connections
- **Buffer management**: Circular buffers for efficient packet handling
- **Comprehensive testing**: Feature-rich tester application

## Quick Start

### Building the Library

```bash
# Debug build (default)
make

# Release build
make release

# Clean build artifacts
make clean

# Build with specific configuration
make DEBUG=1 OPTIMIZE=1
```

### Makefile Targets

| Target | Purpose |
|--------|---------|
| `all` (default) | Build library and tester in debug mode |
| `release` | Build optimized release version (-O2, no debug symbols) |
| `debug` | Build debug version (-Og, -g, -DDEBUG) |
| `lib` | Build only the static library |
| `tester` | Build only the tester application |
| `clean` | Remove all build artifacts |
| `install` | Install library and headers to system (requires sudo) |
| `uninstall` | Remove installed files from system |

**Build Configuration:**
- `DEBUG=1`: Enable debug symbols and logging
- `OPTIMIZE=1`: Enable compiler optimizations
- `STATIC=1`: Build static library only
- `PREFIX=/path`: Set installation prefix (default: /usr/local)

## API Documentation

### Server API

#### Basic Server Usage

```c
#include <libtcp.h>

// Callback functions
void on_client_connected(tcp_client_info_t* client) {
    printf("Client %d connected from %s:%d\n", 
           client->id, client->address, client->port);
}

void on_client_disconnected(tcp_client_info_t* client) {
    printf("Client %d disconnected\n", client->id);
}

void on_data_received(tcp_client_info_t* client, const char* data, size_t length) {
    printf("Received %zu bytes from client %d: %.*s\n", 
           length, client->id, (int)length, data);
    
    // Echo back to client
    tcp_server_send_to_client(server, client->id, data, length);
}

void on_error(tcp_client_info_t* client, tcp_error_code_t error, const char* message) {
    printf("Client %d error: %s\n", client->id, message);
}

int main() {
    tcp_server_t* server;
    tcp_error_code_t result;
    
    // Create server
    result = tcp_server_create(&server, TCP_ADDRESS_TYPE_IPV4, 100);
    if (result != TCP_ERROR_NONE) {
        fprintf(stderr, "Failed to create server: %s\n", tcp_get_error_string(result));
        return 1;
    }
    
    // Start server
    result = tcp_server_start(server, 
                             on_client_connected,
                             on_client_disconnected, 
                             on_data_received,
                             on_error);
    if (result != TCP_ERROR_NONE) {
        fprintf(stderr, "Failed to start server: %s\n", tcp_get_error_string(result));
        tcp_server_destroy(server);
        return 1;
    }
    
    // Bind to address and port
    result = tcp_server_bind(server, "0.0.0.0", 8080);
    if (result != TCP_ERROR_NONE) {
        fprintf(stderr, "Failed to bind server: %s\n", tcp_get_error_string(result));
        tcp_server_stop(server);
        tcp_server_destroy(server);
        return 1;
    }
    
    printf("Server running on port 8080. Press Ctrl+C to exit.\n");
    
    // Keep server running
    while (1) {
        sleep(1);
    }
    
    // Cleanup
    tcp_server_stop(server);
    tcp_server_destroy(server);
    return 0;
}
```

#### Server API Functions

| Function | Description |
|----------|-------------|
| `tcp_server_create()` | Create a new TCP server instance |
| `tcp_server_destroy()` | Destroy server and free resources |
| `tcp_server_start()` | Start server with callback functions |
| `tcp_server_stop()` | Stop server and close all connections |
| `tcp_server_bind()` | Bind server to address and port |
| `tcp_server_send_to_client()` | Send data to specific client |
| `tcp_server_disconnect_client()` | Disconnect specific client |
| `tcp_server_get_stats()` | Get server statistics |

### Client API

#### Basic Client Usage

```c
#include <libtcp.h>

// Callback functions
void on_connected(tcp_client_t* client) {
    printf("Connected to server\n");
    
    // Send initial message
    const char* message = "Hello, Server!";
    tcp_client_send(client, message, strlen(message));
}

void on_disconnected(tcp_client_t* client) {
    printf("Disconnected from server\n");
}

void on_data_received(tcp_client_t* client, const char* data, size_t length) {
    printf("Received %zu bytes: %.*s\n", length, (int)length, data);
}

void on_error(tcp_client_t* client, tcp_error_code_t error, const char* message) {
    printf("Client error: %s\n", message);
}

int main() {
    tcp_client_t* client;
    tcp_error_code_t result;
    
    // Create client
    result = tcp_client_create(&client, TCP_ADDRESS_TYPE_IPV4);
    if (result != TCP_ERROR_NONE) {
        fprintf(stderr, "Failed to create client: %s\n", tcp_get_error_string(result));
        return 1;
    }
    
    // Set callbacks
    tcp_client_set_callbacks(client,
                            on_connected,
                            on_disconnected,
                            on_data_received,
                            on_error);
    
    // Connect to server
    result = tcp_client_connect(client, "127.0.0.1", 8080);
    if (result != TCP_ERROR_NONE) {
        fprintf(stderr, "Failed to connect: %s\n", tcp_get_error_string(result));
        tcp_client_destroy(client);
        return 1;
    }
    
    printf("Connecting to server...\n");
    
    // Keep client running
    sleep(10);
    
    // Cleanup
    tcp_client_disconnect(client);
    tcp_client_destroy(client);
    return 0;
}
```

#### Client API Functions

| Function | Description |
|----------|-------------|
| `tcp_client_create()` | Create a new TCP client instance |
| `tcp_client_destroy()` | Destroy client and free resources |
| `tcp_client_set_callbacks()` | Set callback functions for events |
| `tcp_client_connect()` | Connect to server |
| `tcp_client_disconnect()` | Disconnect from server |
| `tcp_client_send()` | Send data to server |
| `tcp_client_get_stats()` | Get client statistics |

### Error Handling

```c
tcp_error_code_t result = tcp_server_create(&server, TCP_ADDRESS_TYPE_IPV4, 100);
if (result != TCP_ERROR_NONE) {
    const char* error_str = tcp_get_error_string(result);
    fprintf(stderr, "Error: %s\n", error_str);
}
```

**Error Codes:**
- `TCP_ERROR_NONE` - No error
- `TCP_ERROR_INVALID_ARGUMENT` - Invalid function argument
- `TCP_ERROR_OUT_OF_MEMORY` - Memory allocation failed
- `TCP_ERROR_SOCKET_CREATION_FAILED` - Socket creation failed
- `TCP_ERROR_BIND_FAILED` - Address binding failed
- `TCP_ERROR_CONNECTION_REFUSED` - Connection refused by server
- `TCP_ERROR_CONNECTION_TIMEOUT` - Connection timeout
- `TCP_ERROR_CONNECTION_RESET` - Connection reset by peer
- `TCP_ERROR_READ_FAILED` - Data read failed
- `TCP_ERROR_WRITE_FAILED` - Data write failed

## Compilation

### Manual Compilation

```bash
# Compile with libtcp
gcc -std=c11 -Wall -Iinclude your_program.c -L./build/debug -ltcp -lpthread -o your_program

# For static linking
gcc -std=c11 -Wall -Iinclude your_program.c build/debug/libtcp.a -lpthread -o your_program
```

### Makefile Integration

```makefile
CFLAGS = -std=c11 -Wall -Ipath/to/libtcp/include
LDFLAGS = -Lpath/to/libtcp/build/debug -ltcp -lpthread

your_program: your_program.c
	$(CC) $(CFLAGS) $< $(LDFLAGS) -o $@
```

## Tester Application

The included tester application provides comprehensive testing capabilities with detailed parameter control.

### Basic Usage

```bash
# Run as server
./build/debug/tester --server

# Run as client
./build/debug/tester --client

# Run both (demo mode)
./build/debug/tester --both
```

### Complete Parameter Reference

#### Network Options

| Parameter | Description | Default |
|-----------|-------------|---------|
| `-b, --bind-addr ADDR` | Server bind address | 0.0.0.0 |
| `-s, --server-addr ADDR` | Server address for client | 127.0.0.1 |
| `-p, --port PORT` | TCP port number | 8080 |
| `-6, --ipv6` | Use IPv6 instead of IPv4 | IPv4 |

#### Server Options

| Parameter | Description | Default |
|-----------|-------------|---------|
| `-m, --max-connections N` | Maximum concurrent connections | 100 |
| `-t, --threads N` | Thread pool size | 4 |
| `-e, --echo` | Enable echo mode (echo back received data) | disabled |

#### Client Options

| Parameter | Description | Default |
|-----------|-------------|---------|
| `-c, --clients N` | Number of client connections | 1 |
| `-i, --interval MS` | Send interval in milliseconds | 1000 |
| `-M, --message TEXT` | Test message to send | 'Hello from client' |

#### Buffer Options

| Parameter | Description | Default |
|-----------|-------------|---------|
| `--rx-buffer SIZE` | Receive buffer size in bytes | 4096 |
| `--tx-buffer SIZE` | Transmit buffer size in bytes | 2048 |
| `--keepalive SEC` | Keepalive interval in seconds | 60 |
| `--epoll-timeout MS` | Epoll timeout in milliseconds | 100 |

#### Runtime Options

| Parameter | Description | Default |
|-----------|-------------|---------|
| `-d, --duration SEC` | Test duration in seconds | unlimited |
| `-l, --log-level LEVEL` | Log level: error\|warn\|info\|debug | info |
| `--stats` | Enable periodic statistics output | disabled |
| `--stats-interval SEC` | Statistics print interval | 10 |

#### Other Options

| Parameter | Description |
|-----------|-------------|
| `-h, --help` | Show help message |
| `-v, --version` | Show version information |

### Tester Examples

#### Basic Server with Echo

```bash
./build/debug/tester --server --port 8080 --echo --stats
```

#### Client Connection Test

```bash
./build/debug/tester --client --server-addr 127.0.0.1 --port 8080 --interval 500
```

#### IPv6 Server

```bash
./build/debug/tester --server --ipv6 --bind-addr :: --port 9090
```

#### High-Performance Stress Test

```bash
# Server
./build/debug/tester --server --max-connections 1000 --threads 8 --rx-buffer 8192 --stats

# Multiple clients
./build/debug/tester --client --clients 50 --interval 100 --duration 60
```

#### Custom Message Testing

```bash
./build/debug/tester --client --message "Custom test data with special chars: åäö" --interval 2000
```

#### Debug Mode with Verbose Logging

```bash
./build/debug/tester --server --log-level debug --echo --stats --stats-interval 5
```

## Configuration

### Logging Levels

Set logging level via API or tester parameter:

- `TCP_LOG_LEVEL_ERROR` - Only errors
- `TCP_LOG_LEVEL_WARN` - Warnings and errors  
- `TCP_LOG_LEVEL_INFO` - General information (default)
- `TCP_LOG_LEVEL_DEBUG` - Detailed debugging information

```c
tcp_set_log_level(TCP_LOG_LEVEL_DEBUG);
```

### Buffer Sizes

Default buffer sizes can be customized:

```c
// In libtcp_config.h
#define TCP_DEFAULT_RX_BUFFER_SIZE 4096
#define TCP_DEFAULT_TX_BUFFER_SIZE 2048
```

## Architecture

### Design Principles

- **Event-driven I/O**: Uses Linux epoll for efficient event handling
- **Thread separation**: I/O threads separate from callback execution threads
- **Lock-free where possible**: Atomic operations minimize mutex usage
- **Resource management**: Automatic cleanup and resource tracking
- **Error propagation**: Comprehensive error reporting through callbacks

### Thread Model

1. **Main Thread**: Application logic and API calls
2. **I/O Threads**: Handle network events (one per server/client)
3. **Worker Threads**: Execute callbacks in thread pool
4. **Accept Thread**: Handle new connections (server only)

### Performance Characteristics

- **Connections**: Up to 1000 concurrent connections tested
- **Throughput**: Optimized for both high throughput and low latency
- **Memory**: Efficient circular buffer implementation
- **CPU**: Minimal overhead with edge-triggered epoll

## License

This project is released under the MIT License.

## Contributing

1. Fork the repository
2. Create a feature branch
3. Make your changes
4. Add tests if applicable
5. Submit a pull request

## Support

For issues, questions, or contributions, please refer to the project repository or contact the maintainers.
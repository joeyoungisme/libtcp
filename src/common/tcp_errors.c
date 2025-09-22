#include "libtcp_errors.h"

const char* tcp_error_to_string(tcp_error_code_t error_code)
{
    switch (error_code) {
        case TCP_ERROR_NONE:
            return "No error";
            
        /* Network errors (1xx) */
        case TCP_ERROR_CONNECTION_REFUSED:
            return "Connection refused";
        case TCP_ERROR_CONNECTION_TIMEOUT:
            return "Connection timeout";
        case TCP_ERROR_CONNECTION_RESET:
            return "Connection reset by peer";
        case TCP_ERROR_NETWORK_UNREACHABLE:
            return "Network unreachable";
            
        /* System resource errors (2xx) */
        case TCP_ERROR_OUT_OF_MEMORY:
            return "Out of memory";
        case TCP_ERROR_TOO_MANY_OPEN_FILES:
            return "Too many open files";
        case TCP_ERROR_INSUFFICIENT_RESOURCES:
            return "Insufficient system resources";
            
        /* I/O errors (3xx) */
        case TCP_ERROR_WRITE_BUFFER_FULL:
            return "Write buffer full";
        case TCP_ERROR_READ_FAILED:
            return "Read operation failed";
        case TCP_ERROR_WRITE_FAILED:
            return "Write operation failed";
            
        /* API usage errors (4xx) */
        case TCP_ERROR_INVALID_ARGUMENT:
            return "Invalid argument";
        case TCP_ERROR_INVALID_STATE:
            return "Invalid state";
        case TCP_ERROR_CLIENT_NOT_FOUND:
            return "Client not found";
            
        /* Parsing errors (5xx) */
        case TCP_ERROR_ADDRESS_PARSE_FAILED:
            return "Address parsing failed";
        case TCP_ERROR_PORT_INVALID:
            return "Invalid port number";
            
        default:
            return "Unknown error";
    }
}
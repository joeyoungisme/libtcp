#ifndef LIBTCP_ERRORS_H
#define LIBTCP_ERRORS_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * TCP Error Codes
 * Error codes are categorized by ranges:
 * 0: No error
 * 1xx: Network errors
 * 2xx: System resource errors
 * 3xx: I/O errors
 * 4xx: API usage errors
 * 5xx: Parsing errors
 */
typedef enum {
    TCP_ERROR_NONE = 0,
    
    /* Network errors (1xx) */
    TCP_ERROR_CONNECTION_REFUSED = 101,
    TCP_ERROR_CONNECTION_TIMEOUT = 102,
    TCP_ERROR_CONNECTION_RESET = 103,
    TCP_ERROR_NETWORK_UNREACHABLE = 104,
    
    /* System resource errors (2xx) */
    TCP_ERROR_OUT_OF_MEMORY = 201,
    TCP_ERROR_TOO_MANY_OPEN_FILES = 202,
    TCP_ERROR_INSUFFICIENT_RESOURCES = 203,
    
    /* I/O errors (3xx) */
    TCP_ERROR_WRITE_BUFFER_FULL = 301,
    TCP_ERROR_READ_FAILED = 302,
    TCP_ERROR_WRITE_FAILED = 303,
    
    /* API usage errors (4xx) */
    TCP_ERROR_INVALID_ARGUMENT = 401,
    TCP_ERROR_INVALID_STATE = 402,
    TCP_ERROR_CLIENT_NOT_FOUND = 403,
    
    /* Parsing errors (5xx) */
    TCP_ERROR_ADDRESS_PARSE_FAILED = 501,
    TCP_ERROR_PORT_INVALID = 502
} tcp_error_code_t;

/**
 * Convert error code to human-readable string
 * @param error_code Error code to convert
 * @return Static string describing the error (never NULL)
 */
const char* tcp_error_to_string(tcp_error_code_t error_code);

#ifdef __cplusplus
}
#endif

#endif /* LIBTCP_ERRORS_H */
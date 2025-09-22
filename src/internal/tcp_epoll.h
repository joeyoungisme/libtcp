#ifndef TCP_EPOLL_H
#define TCP_EPOLL_H

#include "tcp_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Initialize epoll for server I/O operations
 * @return epoll file descriptor on success, -1 on failure
 */
int tcp_epoll_create(void);

/**
 * Add file descriptor to epoll monitoring
 * @param epoll_fd Epoll file descriptor
 * @param fd File descriptor to monitor
 * @param events Events to monitor (EPOLLIN, EPOLLOUT, etc.)
 * @param data User data associated with this fd
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_epoll_add(int epoll_fd, int fd, uint32_t events, void* data);

/**
 * Modify file descriptor events in epoll
 * @param epoll_fd Epoll file descriptor
 * @param fd File descriptor to modify
 * @param events New events to monitor
 * @param data User data associated with this fd
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_epoll_modify(int epoll_fd, int fd, uint32_t events, void* data);

/**
 * Remove file descriptor from epoll monitoring
 * @param epoll_fd Epoll file descriptor
 * @param fd File descriptor to remove
 * @return TCP_ERROR_NONE on success, error code on failure
 */
tcp_error_code_t tcp_epoll_remove(int epoll_fd, int fd);

/**
 * Wait for epoll events
 * @param epoll_fd Epoll file descriptor
 * @param events Array to store events
 * @param max_events Maximum number of events to return
 * @param timeout_ms Timeout in milliseconds (-1 for infinite)
 * @return Number of events received, -1 on error
 */
int tcp_epoll_wait(int epoll_fd, struct epoll_event* events, int max_events, int timeout_ms);

/**
 * Close epoll file descriptor
 * @param epoll_fd Epoll file descriptor to close
 */
void tcp_epoll_close(int epoll_fd);

#ifdef __cplusplus
}
#endif

#endif /* TCP_EPOLL_H */
#include "tcp_epoll.h"
#include "tcp_internal.h"
#include <unistd.h>
#include <errno.h>
#include <string.h>

int tcp_epoll_create(void)
{
    int epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd == -1) {
        TCP_LOG_ERROR("Failed to create epoll instance: %s", strerror(errno));
        return -1;
    }

    TCP_LOG_DEBUG("Created epoll instance: fd=%d", epoll_fd);
    return epoll_fd;
}

tcp_error_code_t tcp_epoll_add(int epoll_fd, int fd, uint32_t events, void* data)
{
    if (epoll_fd == -1 || fd == -1) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    struct epoll_event ev;
    ev.events = events;
    ev.data.ptr = data;

    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &ev) == -1) {
        TCP_LOG_ERROR("Failed to add fd %d to epoll: %s", fd, strerror(errno));
        if (errno == ENOMEM) {
            return TCP_ERROR_OUT_OF_MEMORY;
        } else if (errno == ENOSPC) {
            return TCP_ERROR_INSUFFICIENT_RESOURCES;
        }
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    TCP_LOG_DEBUG("Added fd %d to epoll with events 0x%x", fd, events);
    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_epoll_modify(int epoll_fd, int fd, uint32_t events, void* data)
{
    if (epoll_fd == -1 || fd == -1) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    struct epoll_event ev;
    ev.events = events;
    ev.data.ptr = data;

    if (epoll_ctl(epoll_fd, EPOLL_CTL_MOD, fd, &ev) == -1) {
        TCP_LOG_ERROR("Failed to modify fd %d in epoll: %s", fd, strerror(errno));
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    TCP_LOG_DEBUG("Modified fd %d in epoll with events 0x%x", fd, events);
    return TCP_ERROR_NONE;
}

tcp_error_code_t tcp_epoll_remove(int epoll_fd, int fd)
{
    if (epoll_fd == -1 || fd == -1) {
        return TCP_ERROR_INVALID_ARGUMENT;
    }

    if (epoll_ctl(epoll_fd, EPOLL_CTL_DEL, fd, NULL) == -1) {
        /* It's okay if the fd was already removed */
        if (errno != ENOENT) {
            TCP_LOG_ERROR("Failed to remove fd %d from epoll: %s", fd, strerror(errno));
            return TCP_ERROR_INVALID_ARGUMENT;
        }
    }

    TCP_LOG_DEBUG("Removed fd %d from epoll", fd);
    return TCP_ERROR_NONE;
}

int tcp_epoll_wait(int epoll_fd, struct epoll_event* events, int max_events, int timeout_ms)
{
    if (epoll_fd == -1 || !events || max_events <= 0) {
        return -1;
    }

    int event_count = epoll_wait(epoll_fd, events, max_events, timeout_ms);
    
    if (event_count == -1) {
        if (errno != EINTR) {
            TCP_LOG_ERROR("epoll_wait failed: %s", strerror(errno));
        }
        return -1;
    }

    if (event_count > 0) {
        TCP_LOG_DEBUG("epoll_wait returned %d events", event_count);
    }

    return event_count;
}

void tcp_epoll_close(int epoll_fd)
{
    if (epoll_fd != -1) {
        close(epoll_fd);
        TCP_LOG_DEBUG("Closed epoll fd %d", epoll_fd);
    }
}
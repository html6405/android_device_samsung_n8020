// SPDX-License-Identifier: Apache-2.0
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <linux/sock_diag.h>
#include <linux/unix_diag.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#include <android/log.h>
#include <cutils/properties.h>
#endif

static const char primary[] = "/sys/class/net/rmnet_usb0/device";
static const char qmux_socket[] = "/dev/socket/qmux_radio/qmux_connect_socket";
enum { tcp_listen_state = 10 };

struct usb_snapshot {
    char iface[PATH_MAX];
    unsigned long devnum;
    ino_t inode;
};

static bool read_attr(const char *dir, const char *name, char *value, size_t capacity) {
    char path[PATH_MAX];
    int n = snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= sizeof(path)) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    ssize_t count = read(fd, value, capacity - 1);
    close(fd);
    if (count <= 0 || (size_t)count >= capacity - 1) return false;
    value[count] = 0;
    value[strcspn(value, "\r\n")] = 0;
    return true;
}

static int get_usb(struct usb_snapshot *state, const char **reason) {
    char expected[PATH_MAX], path[PATH_MAX], parent[PATH_MAX], value[32];
    unsigned bus;
    struct stat st;
    if (!realpath(primary, state->iface)) {
        int error = errno;
        *reason = "primary_realpath";
        return error;
    }
    if (sscanf(state->iface, "/sys/devices/platform/s5p-ehci/usb%u/", &bus) != 1 ||
        !bus || bus > 999) {
        *reason = "wrong_usb_controller";
        return ENODEV;
    }
    snprintf(parent, sizeof(parent), "/sys/devices/platform/s5p-ehci/usb%u/%u-2", bus, bus);
    snprintf(expected, sizeof(expected), "/sys/devices/platform/s5p-ehci/usb%u/%u-2/%u-2:1.6",
             bus, bus, bus);
    if (strcmp(state->iface, expected)) {
        *reason = "wrong_internal_port_or_interface";
        return ENODEV;
    }
    snprintf(path, sizeof(path), "%s/driver", expected);
    if (!realpath(path, expected) || strcmp(expected, "/sys/bus/usb/drivers/rmnet_usb")) {
        *reason = "rmnet_driver_unverified";
        return ENODEV;
    }
    if (!read_attr(parent, "idVendor", value, sizeof(value)) || strcmp(value, "05c6") ||
        !read_attr(parent, "idProduct", value, sizeof(value)) || strcmp(value, "904c")) {
        *reason = "not_verified_904c_runtime";
        return ENODEV;
    }
    if (!read_attr(state->iface, "bInterfaceNumber", value, sizeof(value)) || strcmp(value, "06")) {
        *reason = "wrong_interface_number";
        return ENODEV;
    }
    if (!read_attr(parent, "devnum", value, sizeof(value)) || stat(parent, &st)) {
        *reason = "usb_generation_unverified";
        return ENODEV;
    }
    char *end = NULL;
    errno = 0;
    state->devnum = strtoul(value, &end, 10);
    if (errno || end == value || *end || !state->devnum || state->devnum > 127) {
        *reason = "invalid_usb_devnum";
        return EINVAL;
    }
    state->inode = st.st_ino;
    return 0;
}

static bool same_usb(const struct usb_snapshot *a, const struct usb_snapshot *b) {
    return a->devnum == b->devnum && a->inode == b->inode && !strcmp(a->iface, b->iface);
}

static bool has_matching_attrs(struct nlmsghdr *header, const struct stat *socket_stat) {
    struct unix_diag_msg *diag = NLMSG_DATA(header);
    if (header->nlmsg_len < NLMSG_LENGTH(sizeof(*diag)) ||
        diag->udiag_family != AF_UNIX || diag->udiag_type != SOCK_STREAM ||
        diag->udiag_state != tcp_listen_state) return false;
    unsigned left = header->nlmsg_len - NLMSG_LENGTH(sizeof(*diag));
    struct rtattr *attr = (void *)((char *)diag + NLMSG_ALIGN(sizeof(*diag)));
    bool pathname = false, inode = false;
    while (RTA_OK(attr, left)) {
        const void *data = RTA_DATA(attr);
        size_t size = RTA_PAYLOAD(attr);
        if (attr->rta_type == UNIX_DIAG_NAME) {
            size_t expected = sizeof(qmux_socket) - 1;
            pathname = (size == expected || (size == expected + 1 &&
                       ((const char *)data)[expected] == 0)) &&
                       !memcmp(data, qmux_socket, expected);
        } else if (attr->rta_type == UNIX_DIAG_VFS && size == sizeof(struct unix_diag_vfs)) {
            struct unix_diag_vfs vfs;
            memcpy(&vfs, data, sizeof(vfs));
            inode = vfs.udiag_vfs_ino == (uint32_t)socket_stat->st_ino;
        }
        attr = RTA_NEXT(attr, left);
    }
    return !left && pathname && inode;
}

static int __attribute__((unused)) passive_listener(const struct stat *socket_stat) {
    struct sockaddr_nl kernel = {.nl_family = AF_NETLINK};
    struct sockaddr_nl local = {.nl_family = AF_NETLINK};
    struct {
        struct nlmsghdr header;
        struct unix_diag_req diag;
    } req = {
        .header = {.nlmsg_len = sizeof(req), .nlmsg_type = SOCK_DIAG_BY_FAMILY,
                   .nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP, .nlmsg_seq = 1},
        .diag = {.sdiag_family = AF_UNIX, .udiag_states = 1U << tcp_listen_state,
                 .udiag_show = UDIAG_SHOW_NAME | UDIAG_SHOW_VFS,
                 .udiag_cookie = {~0U, ~0U}},
    };
    int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_SOCK_DIAG);
    if (fd < 0) return errno;
    int result = EIO;
    if (bind(fd, (const struct sockaddr *)&local, sizeof(local)) < 0 ||
        sendto(fd, &req, sizeof(req), 0, (const struct sockaddr *)&kernel, sizeof(kernel)) < 0) {
        result = errno;
        goto finish;
    }
    bool found = false;
    /* Bound both receive wait and total packets even for malformed dumps. */
    for (unsigned packet = 0; packet < 8; packet++) {
        union { struct nlmsghdr align; unsigned char bytes[8192]; } buffer;
        struct sockaddr_nl sender = {0};
        struct iovec iov = {.iov_base = buffer.bytes, .iov_len = sizeof(buffer.bytes)};
        struct msghdr msg = {.msg_name = &sender, .msg_namelen = sizeof(sender),
                             .msg_iov = &iov, .msg_iovlen = 1};
        struct pollfd poll_fd = {.fd = fd, .events = POLLIN};
        int ready = poll(&poll_fd, 1, 100);
        if (ready <= 0) {
            result = ready ? errno : ETIMEDOUT;
            goto finish;
        }
        ssize_t count = recvmsg(fd, &msg, 0);
        if (count < 0) {
            result = errno;
            goto finish;
        }
        if (!count || msg.msg_flags & MSG_TRUNC || msg.msg_namelen != (socklen_t)sizeof(sender) ||
            sender.nl_family != AF_NETLINK || sender.nl_pid != 0) {
            result = EPROTO;
            goto finish;
        }
        unsigned left = (unsigned)count;
        struct nlmsghdr *h = (void *)buffer.bytes;
        while (NLMSG_OK(h, left)) {
            if (h->nlmsg_seq != 1 || (h->nlmsg_flags & NLM_F_DUMP_INTR)) {
                result = EAGAIN;
                goto finish;
            }
            if (h->nlmsg_type == NLMSG_DONE) {
                int status = 0;
                if (h->nlmsg_len >= NLMSG_LENGTH(sizeof(status)))
                    memcpy(&status, NLMSG_DATA(h), sizeof(status));
                result = status ? EPROTO : (found ? 0 : ENOLINK);
                goto finish;
            }
            if (h->nlmsg_type == NLMSG_ERROR) {
                struct nlmsgerr error;
                if (h->nlmsg_len >= NLMSG_LENGTH(sizeof(error))) {
                    memcpy(&error, NLMSG_DATA(h), sizeof(error));
                    result = error.error < 0 ? -error.error : EPROTO;
                }
                goto finish;
            }
            if (h->nlmsg_type == SOCK_DIAG_BY_FAMILY && has_matching_attrs(h, socket_stat))
                found = true;
            h = NLMSG_NEXT(h, left);
        }
        if (left) {
            result = EPROTO;
            goto finish;
        }
    }
    result = EOVERFLOW;
finish:
    close(fd);
    return result;
}

static bool __attribute__((unused)) observe(struct usb_snapshot *runtime, ino_t *listener) {
    struct usb_snapshot before = {0}, after = {0};
    struct stat socket_before, socket_after;
    const char *usb_reason = "runtime_usb_verified", *qmux_reason = "listener_verified";
    int usb_error = get_usb(&before, &usb_reason);
    int socket_error = 0;
    if (lstat(qmux_socket, &socket_before) < 0) {
        socket_error = errno;
        qmux_reason = "qmux_socket_lstat";
    } else if (!S_ISSOCK(socket_before.st_mode)) {
        socket_error = ENOTSOCK;
        qmux_reason = "qmux_socket_not_socket";
    } else if ((socket_error = passive_listener(&socket_before))) {
        qmux_reason = socket_error == ENOLINK ? "qmux_socket_not_listening" : "qmux_diag_failed";
    } else if (lstat(qmux_socket, &socket_after) < 0 ||
               socket_before.st_dev != socket_after.st_dev ||
               socket_before.st_ino != socket_after.st_ino) {
        socket_error = EAGAIN;
        qmux_reason = "qmux_socket_changed";
    }
    if (!usb_error && !socket_error &&
        (get_usb(&after, &usb_reason) || !same_usb(&before, &after))) {
        usb_error = EAGAIN;
        usb_reason = "usb_changed_during_diag";
    }
    const char *state = usb_error || socket_error ? "not_ready" : "structurally_ready";
    static unsigned last_log;
    static const char *last_state;
    if (last_state != state || ++last_log >= 15) {
        __android_log_print(ANDROID_LOG_INFO, "n8020-rild-gate",
                            "%s: usb=%s (%d) qmux=%s (%d)",
                            state, usb_reason, usb_error, qmux_reason,
                            socket_error);
        last_state = state;
        last_log = 0;
    }
    if (usb_error || socket_error)
        return false;
    *runtime = after;
    *listener = socket_after.st_ino;
    return true;
}

static const char ready_property[] = "sys.n8020.modem.transport_ready";
static const char generation_property[] = "sys.n8020.modem.transport_generation";

static void format_generation(char *value, const struct usb_snapshot *runtime, ino_t listener) {
    snprintf(value, PROP_VALUE_MAX, "%lu:%ju:%ju", runtime->devnum,
             (uintmax_t)runtime->inode, (uintmax_t)listener);
}

int main(void) {
#ifdef N8020_RILD_LAUNCHER
    for (;;) {
        struct usb_snapshot runtime = {0};
        const char *reason = NULL;
        char ready[PROP_VALUE_MAX] = {0};
        char observed[PROP_VALUE_MAX] = {0}, current[PROP_VALUE_MAX] = {0};
        struct stat listener;
        __system_property_get(ready_property, ready);
        if (!strcmp(ready, "true") && !get_usb(&runtime, &reason) &&
            !lstat(qmux_socket, &listener) && S_ISSOCK(listener.st_mode)) {
            format_generation(current, &runtime, listener.st_ino);
            __system_property_get(generation_property, observed);
            __system_property_get(ready_property, ready);
            if (strcmp(current, observed) || strcmp(ready, "true")) {
                sleep(1);
                continue;
            }
            char *const args[] = {"/vendor/bin/hw/rild", NULL};
            __android_log_print(ANDROID_LOG_INFO, "n8020-rild-gate",
                                "Transport rechecked, starting rild");
            execv(args[0], args);
            __android_log_print(ANDROID_LOG_ERROR, "n8020-rild-gate",
                                "Cannot execute rild: %s", strerror(errno));
            return 1;
        }
        sleep(1);
    }
#else
    struct usb_snapshot previous = {0};
    ino_t previous_listener = 0;
    bool ready = false;
    if (property_set(ready_property, "false") != 0)
        return 1;
    for (;;) {
        struct usb_snapshot runtime = {0};
        ino_t listener = 0;
        bool qualified = observe(&runtime, &listener);
        bool unchanged = qualified && previous_listener == listener &&
                         same_usb(&previous, &runtime);
        if (unchanged != ready) {
            char generation[PROP_VALUE_MAX] = {0};
            if (unchanged)
                format_generation(generation, &runtime, listener);
            int result = property_set(generation_property, generation);
            if (!unchanged || !result) {
                if (property_set(ready_property, unchanged ? "true" : "false") == 0)
                    ready = unchanged;
            }
        }
        if (qualified)
            previous = runtime;
        previous_listener = qualified ? listener : 0;
        sleep(2);
    }
#endif
}

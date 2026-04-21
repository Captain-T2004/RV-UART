#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/select.h>
#include <sys/time.h>

#define BAUD_RATE    B9600
#define TIMEOUT_SEC  60
#define BUF_SIZE     1024

/*
 * configure_uart - set up the UART port via termios
 *
 * Uses cfmakeraw() as a base (clears all processing flags), then
 * explicitly sets 1 stop bit & no hardware flow control on top.
 * CLOCAL  - ignore modem control lines
 * CREAD   - enable receiver
 *
 * Returns 0 on success, -1 on failure.
 */
int configure_uart(int fd)
{
    struct termios tty;

    if (tcgetattr(fd, &tty) == -1) {
        perror("tcgetattr");
        return -1;
    }

    cfmakeraw(&tty);

    /* Enable receiver, ignore modem control lines */
    tty.c_cflag |= (CLOCAL | CREAD);

    /* 1 stop bit */
    tty.c_cflag &= ~CSTOPB;

    /* No hardware flow control */
    tty.c_cflag &= ~CRTSCTS;

    /*
     * VMIN=1, VTIME=0: read() blocks until at least 1 byte arrives.
     * select() sits in front of read() anyway, so this is fine.
     */
    tty.c_cc[VMIN]  = 1;
    tty.c_cc[VTIME] = 0;

    cfsetispeed(&tty, BAUD_RATE);
    cfsetospeed(&tty, BAUD_RATE);

    if (tcsetattr(fd, TCSANOW, &tty) == -1) {
        perror("tcsetattr");
        return -1;
    }

    return 0;
}

/*
 * uart_send - write buf of len bytes to the UART fd
 *
 * Returns 0 on success, -1 on failure.
 */
int uart_send(int fd, const char *buf, size_t len)
{
    while (len > 0) {
        ssize_t written = write(fd, buf, len);
        if (written == -1) {
            if (errno == EINTR) continue;
            perror("write to UART");
            return -1;
        }
        buf += written;
        len -= written;
    }
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <device>\n", argv[0]);
        return 1;
    }

    const char *uart_device = argv[1];

    /* O_NOCTTY: don't let this fd become the process's controlling terminal */
    int fd = open(uart_device, O_RDWR | O_NOCTTY);
    if (fd == -1) {
        fprintf(stderr, "open %s: %s\n", uart_device, strerror(errno));
        return 1;
    }

    if (configure_uart(fd) == -1) {
        close(fd);
        return 1;
    }

    /* Transmit a test message on startup */
    const char *init_msg = "UART init OK\r\n";
    if (uart_send(fd, init_msg, strlen(init_msg)) == -1) {
        close(fd);
        return 1;
    }

    printf("[info] UART open on %s. Type to send, Ctrl+C to quit.\n", uart_device);

    char buf[BUF_SIZE];

    /*
     * Main I/O loop:
     *   select() watches two fds simultaneously:
     *     - fd        (UART): incoming bytes from the wire  -> print to stdout
     *     - STDIN_FILENO    : user keyboard input           -> transmit over UART
     */
    while (1) {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(fd, &read_fds);
        FD_SET(STDIN_FILENO, &read_fds);

        struct timeval tv = { .tv_sec = TIMEOUT_SEC, .tv_usec = 0 };

        int ready = select(fd + 1, &read_fds, NULL, NULL, &tv);
        if (ready == -1) {
            if (errno == EINTR)
                continue;   /* interrupted by signal, retry */
            perror("select");
            break;
        } else if (ready == 0) {
            /* Timeout expired nothing to do, just loop back, if this was a real device we might have to do something here */
            continue;
        }

        /* Data arrived from UART, read and print it */
        if (FD_ISSET(fd, &read_fds)) {
            ssize_t n = read(fd, buf, sizeof(buf));
            if (n > 0) {
                if (write(STDOUT_FILENO, "[RECEIVED] ", 11) == -1) perror("write to stdout");
                if (write(STDOUT_FILENO, buf, n) == -1) perror("write to stdout");
            } else if (n == 0) {
                fprintf(stderr, "[EOF] UART device disconnected\n");
                break;
            } else {
                if (errno == EINTR)
                    continue;
                perror("read from UART");
                break;
            }
        }

        /* User typed something, forward it to UART */
        if (FD_ISSET(STDIN_FILENO, &read_fds)) {
            ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
            if (n > 0) {
                if (uart_send(fd, buf, n) == -1)
                    break;
            } else if (n == 0) {
                /* stdin closed (Ctrl+D) */
                printf("[info] stdin closed, exiting\n");
                break;
            }
        }
    }

    close(fd);
    return 0;
}
#define _POSIX_C_SOURCE 200809L
#if defined(__APPLE__) && defined(__MACH__)
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#endif

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/time.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "cobs.h"
#include "wire.h"

#define BASEBAND_MIN_INTERVAL_MS 20
#define BASEBAND_MAX_INTERVAL_MS 40
#define DEBUG_INTERVAL_MS 1000
#define UART_DEFAULT_BAUD 115200
#define BASEBAND_STREAM 0

struct frame_buffer {
    uint8_t buf[WIRE_MAX_FRAME_SIZE];
    size_t len;
};

static volatile sig_atomic_t keep_running = 1;
static size_t dump_tx_offset = 0;
static size_t dump_rx_offset = 0;

static void dump_bytes(const char *label, const uint8_t *data, size_t len, size_t *offset);

static void die(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
    fputc('\n', stderr);
    exit(EXIT_FAILURE);
}

static void handle_signal(int signo) {
    (void)signo;
    keep_running = 0;
}

static speed_t baud_flag(int baud) {
    switch (baud) {
        case 9600:
            return B9600;
        case 19200:
            return B19200;
        case 38400:
            return B38400;
#ifdef B57600
        case 57600:
            return B57600;
#endif
#ifdef B115200
        case 115200:
            return B115200;
#endif
#ifdef B230400
        case 230400:
            return B230400;
#endif
#ifdef B460800
        case 460800:
            return B460800;
#endif
#ifdef B921600
        case 921600:
            return B921600;
#endif
        default:
            return 0;
    }
}

static int configure_serial(int fd, int baud) {
    struct termios t;
    if (tcgetattr(fd, &t) != 0) {
        return -1;
    }

    cfmakeraw(&t);
    speed_t flag = baud_flag(baud);
    if (flag == 0) {
        errno = EINVAL;
        return -1;
    }
    cfsetispeed(&t, flag);
    cfsetospeed(&t, flag);
    t.c_cflag |= (CLOCAL | CREAD);
    t.c_cflag &= ~CSTOPB;
    t.c_cflag &= ~CSTOPB;
#ifdef CRTSCTS
    t.c_cflag &= ~CRTSCTS;
#endif
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;

    if (tcsetattr(fd, TCSANOW, &t) != 0) {
        return -1;
    }
    return 0;
}

static int open_serial(const char *path, int baud) {
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        return -1;
    }
    if (configure_serial(fd, baud) != 0) {
        close(fd);
        return -1;
    }
    int flags = fcntl(fd, F_GETFL);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
    }
    return fd;
}

static struct timespec timespec_now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts;
}

static struct timespec timespec_add_ms(struct timespec ts, int ms) {
    ts.tv_sec += ms / 1000;
    ts.tv_nsec += (long)(ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    return ts;
}

static long timespec_diff_ms(struct timespec future, struct timespec now) {
    long sec = (long)(future.tv_sec - now.tv_sec);
    long nsec = (long)(future.tv_nsec - now.tv_nsec);
    return sec * 1000L + nsec / 1000000L;
}

static void log_fw(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    fprintf(stderr, "[FW] ");
    vfprintf(stderr, fmt, args);
    fputc('\n', stderr);
    va_end(args);
}

static int send_packet(int fd, const struct wire_packet *pkt) {
    uint8_t raw[WIRE_MAX_PACKET_SIZE];
    uint8_t encoded[WIRE_MAX_FRAME_SIZE];
    size_t raw_len = wire_pack(pkt, raw, sizeof(raw));
    if (raw_len == 0) {
        return -1;
    }
    size_t encoded_len = cobs_encode(raw, raw_len, encoded, sizeof(encoded) - 1);
    if (encoded_len == 0) {
        return -1;
    }
    encoded[encoded_len++] = 0x00;
    ssize_t written = write(fd, encoded, encoded_len);
    if (written == (ssize_t)encoded_len) {
        dump_bytes("T", encoded, encoded_len, &dump_tx_offset);
        return 0;
    }
    return -1;
}

static void build_baseband_payload(uint8_t *payload, size_t payload_len, bool sixteen_bit, uint16_t duration_ms) {
    if (payload_len < 4) {
        return;
    }
    payload[0] = BASEBAND_STREAM;
    payload[1] = sixteen_bit ? 1 : 0;
    payload[2] = (uint8_t)(duration_ms & 0xFF);
    payload[3] = (uint8_t)((duration_ms >> 8) & 0xFF);
    for (size_t i = 4; i < payload_len; ++i) {
        payload[i] = (uint8_t)(rand() & 0xFF);
    }
}

static int emit_baseband(int fd, uint8_t *seq_tx) {
    bool sixteen_bit = (rand() % 2) == 0;
    size_t samples = (rand() % 2) ? 960 : 480;
    size_t sample_bytes = sixteen_bit ? samples * 2 : samples;
    size_t payload_len = 4 + sample_bytes;
    uint8_t *payload = malloc(payload_len);
    if (!payload) {
        return -1;
    }
    uint16_t duration_ms = samples == 960 ? 40 : 20;
    build_baseband_payload(payload, payload_len, sixteen_bit, duration_ms);

    struct wire_packet pkt = {
        .flags = 0,
        .seq = (*seq_tx)++,
        .type = WIRE_PACKET_BASEBAND,
        .count = 1,
        .tlvs =
            {
                {
                    .tag = WIRE_TLV_BASEBAND,
                    .length = (uint16_t)payload_len,
                    .value = payload,
                },
            },
    };

    log_fw("Emit baseband: %zu bytes seq=%u", sample_bytes, pkt.seq);
    int rc = send_packet(fd, &pkt);
    free(payload);
    return rc;
}

static int emit_debug(int fd, uint8_t *seq_tx) {
    uint8_t payload[6];
    uint16_t irq = (uint16_t)(rand() % 2048);
    uint16_t fifo = (uint16_t)(rand() % 512);
    payload[0] = 0x01;
    payload[1] = 0x00;
    payload[2] = (uint8_t)(irq & 0xFF);
    payload[3] = (uint8_t)((irq >> 8) & 0xFF);
    payload[4] = (uint8_t)(fifo & 0xFF);
    payload[5] = (uint8_t)((fifo >> 8) & 0xFF);

    struct wire_packet pkt = {
        .flags = 0,
        .seq = (*seq_tx)++,
        .type = WIRE_PACKET_DEBUG,
        .count = 1,
        .tlvs =
            {
                {
                    .tag = WIRE_TLV_DEBUG,
                    .length = sizeof(payload),
                    .value = payload,
                },
            },
    };

    log_fw("Debug: irq=%u fifo=%u seq=%u", irq, fifo, pkt.seq);
    return send_packet(fd, &pkt);
}

static void send_response(int fd, uint8_t *seq_tx, uint8_t cmd_id, uint8_t status, const char *msg) {
    uint8_t payload[32];
    size_t msg_len = msg ? strlen(msg) : 0;
    if (msg_len > sizeof(payload) - 2) {
        msg_len = sizeof(payload) - 2;
    }
    payload[0] = cmd_id;
    payload[1] = status;
    if (msg_len) {
        memcpy(&payload[2], msg, msg_len);
    }

    struct wire_packet pkt = {
        .flags = 0,
        .seq = (*seq_tx)++,
        .type = WIRE_PACKET_CONTROL,
        .count = 1,
        .tlvs =
            {
                {
                    .tag = WIRE_TLV_RESPONSE,
                    .length = (uint16_t)(msg_len + 2),
                    .value = payload,
                },
            },
    };
    log_fw("Send RESPONSE cmd=0x%02X status=%u seq=%u", cmd_id, status, pkt.seq);
    send_packet(fd, &pkt);
}

static void handle_command_tlv(int fd, uint8_t *seq_tx, const struct wire_packet *pkt, const struct wire_tlv *tlv) {
    if (tlv->length == 0 || !tlv->value) {
        return;
    }
    uint8_t cmd = tlv->value[0];
    log_fw("Receive CMD 0x%02X seq=%u", cmd, pkt->seq);
    switch (cmd) {
        case 0x01:
            send_response(fd, seq_tx, cmd, 0x00, "PONG");
            break;
        case 0x02:
            if (tlv->length >= 3) {
                uint8_t target_rate = tlv->value[1];
                (void)target_rate;
                send_response(fd, seq_tx, cmd, 0x00, "RATEOK");
            } else {
                send_response(fd, seq_tx, cmd, 0x01, "BADLEN");
            }
            break;
        default:
            send_response(fd, seq_tx, cmd, 0xFE, "UNKNOWN");
            break;
    }
}

static void handle_packet(int fd, struct wire_packet *pkt, uint8_t *seq_tx) {
    for (uint8_t i = 0; i < pkt->count; ++i) {
        const struct wire_tlv *tlv = &pkt->tlvs[i];
        if (tlv->tag == WIRE_TLV_COMMAND) {
            handle_command_tlv(fd, seq_tx, pkt, tlv);
        } else if (tlv->tag == WIRE_TLV_RESPONSE) {
            log_fw("RX RESPONSE seq=%u len=%u", pkt->seq, tlv->length);
        } else if (tlv->tag == WIRE_TLV_DEBUG) {
            log_fw("RX DEBUG seq=%u len=%u", pkt->seq, tlv->length);
        } else if (tlv->tag == WIRE_TLV_BASEBAND) {
            log_fw("RX BASEBAND control seq=%u len=%u", pkt->seq, tlv->length);
        } else {
            log_fw("RX TLV tag=0x%02X seq=%u len=%u", tlv->tag, pkt->seq, tlv->length);
        }
    }
}

static void process_frame(int fd, struct frame_buffer *frame, uint8_t *seq_tx) {
    if (frame->len == 0) {
        return;
    }
    uint8_t decoded[WIRE_MAX_PACKET_SIZE];
    int decoded_len = cobs_decode(frame->buf, frame->len, decoded, sizeof(decoded));
    if (decoded_len <= 0) {
        log_fw("COBS decode error");
        frame->len = 0;
        return;
    }
    struct wire_packet pkt;
    if (wire_unpack(decoded, (size_t)decoded_len, &pkt) != 0) {
        log_fw("wire unpack error");
        frame->len = 0;
        return;
    }
    handle_packet(fd, &pkt, seq_tx);
    frame->len = 0;
}

static void pump_serial(int fd, struct frame_buffer *frame, uint8_t *seq_tx) {
    uint8_t tmp[256];
    ssize_t n = read(fd, tmp, sizeof(tmp));
    if (n <= 0) {
        return;
    }
    dump_bytes("R", tmp, (size_t)n, &dump_rx_offset);
    for (ssize_t i = 0; i < n; ++i) {
        uint8_t byte = tmp[i];
        if (byte == 0x00) {
            process_frame(fd, frame, seq_tx);
            frame->len = 0;
            continue;
        }
        if (frame->len < sizeof(frame->buf)) {
            frame->buf[frame->len++] = byte;
        } else {
            frame->len = 0;
        }
    }
}

static void dump_bytes(const char *label, const uint8_t *data, size_t len, size_t *offset) {
    if (!data || len == 0 || !offset) {
        return;
    }
    for (size_t i = 0; i < len; i += 16) {
        size_t chunk = len - i;
        if (chunk > 16) {
            chunk = 16;
        }
        fprintf(stdout, "%s %08zx  ", label, *offset + i);
        for (size_t j = 0; j < chunk; ++j) {
            fprintf(stdout, "%02X ", data[i + j]);
        }
        for (size_t j = chunk; j < 16; ++j) {
            fputs("   ", stdout);
        }
        fputc(' ', stdout);
        for (size_t j = 0; j < chunk; ++j) {
            uint8_t c = data[i + j];
            fputc((c >= 32 && c < 127) ? (char)c : '.', stdout);
        }
        fputc('\n', stdout);
    }
    fflush(stdout);
    *offset += len;
}

static void usage(const char *prog) {
    fprintf(stderr, "Usage: %s -d <serial-device> [-b <baud>]\n", prog);
}

int main(int argc, char **argv) {
    const char *device = getenv("SIM_UART_FIRMWARE_DEV");
    int baud = UART_DEFAULT_BAUD;
    int opt;

    while ((opt = getopt(argc, argv, "d:b:h")) != -1) {
        switch (opt) {
            case 'd':
                device = optarg;
                break;
            case 'b':
                baud = atoi(optarg);
                break;
            case 'h':
            default:
                usage(argv[0]);
                return EXIT_FAILURE;
        }
    }

    if (!device) {
        usage(argv[0]);
        die("Serial device required. Use -d or SIM_UART_FIRMWARE_DEV.");
    }

    srand((unsigned int)time(NULL));

    int fd = open_serial(device, baud);
    if (fd < 0) {
        die("Failed to open %s: %s", device, strerror(errno));
    }
    log_fw("Opened UART %s @ %d", device, baud);

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    struct frame_buffer frame = {0};
    uint8_t seq_tx = 0;

    struct timespec next_baseband = timespec_add_ms(timespec_now(), BASEBAND_MIN_INTERVAL_MS);
    struct timespec next_debug = timespec_add_ms(timespec_now(), DEBUG_INTERVAL_MS);

    while (keep_running) {
        struct timespec now = timespec_now();
        if (timespec_diff_ms(next_baseband, now) <= 0) {
            emit_baseband(fd, &seq_tx);
            int interval = (rand() % (BASEBAND_MAX_INTERVAL_MS - BASEBAND_MIN_INTERVAL_MS + 1)) + BASEBAND_MIN_INTERVAL_MS;
            next_baseband = timespec_add_ms(now, interval);
        }
        if (timespec_diff_ms(next_debug, now) <= 0) {
            emit_debug(fd, &seq_tx);
            next_debug = timespec_add_ms(now, DEBUG_INTERVAL_MS);
        }

        long wait_ms = timespec_diff_ms(next_baseband, now);
        long debug_wait = timespec_diff_ms(next_debug, now);
        if (debug_wait < wait_ms) {
            wait_ms = debug_wait;
        }
        if (wait_ms < 0) {
            wait_ms = 5;
        }

        fd_set readfds;
        FD_ZERO(&readfds);
        FD_SET(fd, &readfds);
        struct timeval tv = {
            .tv_sec = wait_ms / 1000,
            .tv_usec = (wait_ms % 1000) * 1000,
        };

        int ready = select(fd + 1, &readfds, NULL, NULL, &tv);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            die("select failed: %s", strerror(errno));
        } else if (ready > 0 && FD_ISSET(fd, &readfds)) {
            pump_serial(fd, &frame, &seq_tx);
        }
    }

    close(fd);
    log_fw("Shutting down");
    return EXIT_SUCCESS;
}

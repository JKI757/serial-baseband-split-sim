#include "cobs.h"

#include <string.h>

size_t cobs_encode(const uint8_t *input, size_t length, uint8_t *output, size_t max_output) {
    size_t read_index = 0;
    size_t write_index = 1;
    size_t code_index = 0;
    uint8_t code = 1;

    if (length == 0) {
        if (max_output == 0) {
            return 0;
        }
        output[0] = 0x01;
        return 1;
    }

    while (read_index < length) {
        if (write_index >= max_output) {
            return 0;
        }
        if (input[read_index] == 0) {
            output[code_index] = code;
            code_index = write_index++;
            code = 1;
            read_index++;
        } else {
            output[write_index++] = input[read_index++];
            code++;
            if (code == 0xFF) {
                if (code_index >= max_output) {
                    return 0;
                }
                output[code_index] = code;
                code_index = write_index++;
                code = 1;
            }
        }
    }

    if (code_index >= max_output) {
        return 0;
    }
    output[code_index] = code;
    return write_index;
}

int cobs_decode(const uint8_t *input, size_t length, uint8_t *output, size_t max_output) {
    size_t read_index = 0;
    size_t write_index = 0;

    while (read_index < length) {
        uint8_t code = input[read_index++];
        if (code == 0 || read_index + code - 1 > length + 1) {
            return -1;
        }
        for (uint8_t i = 1; i < code; ++i) {
            if (write_index >= max_output) {
                return -1;
            }
            output[write_index++] = input[read_index++];
        }
        if (code < 0xFF && read_index < length) {
            if (write_index >= max_output) {
                return -1;
            }
            output[write_index++] = 0;
        }
    }

    return (int)write_index;
}

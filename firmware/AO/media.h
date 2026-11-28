#ifndef SHIFT_MEDIA_H
#define SHIFT_MEDIA_H
#include "journal.h"

/* A byte transaction can span multiple dispatches. The BSP never spins. */
typedef enum { IO_WAIT, IO_DONE, IO_FAIL } io_step;
io_step board_byte(uint8_t tx, uint8_t *rx);
void board_select(bool radio, bool active);
void board_release(void);
uint32_t board_ms(void);
uint32_t board_us(void);
bool board_adc(uint16_t *raw);
bool board_key(unsigned key);
void board_send_line(char const *text);
void board_led(bool on);
void board_capture(bool on);
void board_reaction(bool on);

typedef enum { MEDIA_INIT, MEDIA_READ, MEDIA_WRITE, RADIO_INIT, RADIO_POLL } media_op;
typedef struct {
    unsigned pc, cmd_pc, frame_pc, reg_pc, i, j, cascade;
    uint32_t at, cmd_arg, ocr, lba;
    uint8_t cmd, r, cmd_i, reg_i, wire[16], frame[10], reply[10];
    uint8_t n, bits, got, reg_rx, temp, level, atqa, block[5], version;
    bool high_capacity, sd_ready, rf_ready;
    uint8_t *sector;
    st_uid uid;
    st_result error;
    media_op op;
} media_io;
void media_begin(media_io *m, media_op op, uint32_t lba, uint8_t sector[512]);
io_step media_step(media_io *m);
#endif

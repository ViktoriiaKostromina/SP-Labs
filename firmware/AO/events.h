#ifndef SHIFT_EVENTS_H
#define SHIFT_EVENTS_H
#include "qpc.h"
#include "media.h"
#include "token_inputs.h"
enum Signal {
    SAMPLE_SIG=Q_USER_SIG, RF_DUE_SIG, RETRY_SIG, STEP_SIG, ADC_SIG, KEY_SIG,
    CARD_SIG, RF_STATE_SIG, SCAN_SIG, APPEND_SIG, READ_SIG, STORED_SIG,
    RECORD_SIG, RECOVER_SIG, LINE_SIG, COMMAND_SIG, PRINT_SIG, DRAIN_SIG,
    BEAT_SIG, CAP_END_SIG, DIAG_SIG, DIAG_NEXT_SIG, RECORD_TX_SIG, RECORD_SENT_SIG
};
typedef struct {
    QEvt super;
    st_entry entry;
    uint32_t time, request;
    uint8_t value, source;
} DataEvt;
typedef struct {QEvt super;uint32_t at;char line[64];} LineEvt;
typedef struct {QEvt super;char text[248];} PrintEvt;
extern QActive *const Shift, *const Bus, *const Panel, *const Console;
void shift_ctor(void);
void bus_ctor(void);
void panel_ctor(void);
void console_ctor(void);
DataEvt *data_event(enum Signal sig);
void post_value(QActive *to,enum Signal sig,uint8_t value,uint32_t time);
bool queue_line(enum Signal sig,const char *fmt,...) __attribute__((format(printf,2,3)));
#define print_line(...) queue_line(PRINT_SIG,__VA_ARGS__)
void platform_stats(const char *cmd);
void platform_tx_drop(void);
void board_take_line(LineEvt *out);
void platform_diag_begin(unsigned group);
bool platform_diag_line(void);
uint32_t platform_lost(void);
uint32_t platform_busy(void);
uint32_t platform_stack(void);
#define TICKS(ms) (((ms)*ST_TICK_HZ+999u)/1000u)
#endif

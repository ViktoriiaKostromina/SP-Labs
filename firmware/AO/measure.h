#ifndef SHIFT_MEASURE_H
#define SHIFT_MEASURE_H
#include <stdint.h>
enum metric { M_BUTTON,M_ADC,M_RFID,M_UART,M_MEDIA,M_EXPORT,M_BEAT,M_LOOP,M_COUNT };
void measured(enum metric id,uint32_t start,uint32_t duration,uint32_t period);
uint32_t bus_wait_peak(void);
uint32_t tx_losses(void);
#endif

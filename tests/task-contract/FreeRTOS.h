/* Host contract adapter: no scheduler or MCU timing is simulated here. */
#define taskENTER_CRITICAL() ((void)0)
#define taskEXIT_CRITICAL() ((void)0)

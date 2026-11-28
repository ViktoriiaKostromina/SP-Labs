Q=firmware/Middlewares/QPC
R=firmware/Middlewares/FreeRTOS
P=tests/rtos-posix/Posix
TICK?=1000
OUT=build/host5/experiments-$(TICK)
all:
	mkdir -p build/host5
	$(CC) -std=gnu11 -O1 -g -pthread -DST_TICK_HZ=$(TICK) -Itests/diagnostic -Ifirmware/AO -I$(Q)/include -I$(Q)/ports/freertos -I$(R)/include -I$(P) -I$(P)/utils tests/diagnostic/experiments.c $(R)/tasks.c $(R)/queue.c $(R)/list.c $(P)/port.c $(P)/utils/wait_for_event.c $(Q)/ports/freertos/qf_port.c $(addprefix $(Q)/src/qf/,qep_hsm.c qf_qact.c qf_act.c qf_dyn.c qf_mem.c qf_time.c qf_ps.c) -o $(OUT)
	for m in owner mutex blocking rtc split starve queue-strict queue-margin pool-strict pool-margin; do timeout 6 $(OUT) $$m || exit $$?; done

.PHONY: handlers
handlers:
	mkdir -p build/host5
	$(CC) -std=gnu11 -O1 -g -pthread -DST_TICK_HZ=$(TICK) -Itests/diagnostic -Ifirmware/AO -I$(Q)/include -I$(Q)/ports/freertos -I$(R)/include -I$(P) -I$(P)/utils tests/diagnostic/handler_windows.c $(R)/tasks.c $(R)/queue.c $(R)/list.c $(P)/port.c $(P)/utils/wait_for_event.c $(Q)/ports/freertos/qf_port.c $(addprefix $(Q)/src/qf/,qep_hsm.c qf_qact.c qf_act.c qf_dyn.c qf_mem.c qf_time.c qf_ps.c) -o $(OUT)-handlers
	for mode in flash-block flash-poll bus-delay controller-busy; do timeout 6 $(OUT)-handlers $$mode || exit $$?; done

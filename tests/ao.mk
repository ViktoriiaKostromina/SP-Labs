Q=firmware/Middlewares/QPC
AO=firmware/AO
H=build/host5
APP=$(AO)/measure.c $(AO)/bus.c $(AO)/console.c $(AO)/media.c $(AO)/panel.c $(AO)/shift.c firmware/App/session.c firmware/App/journal.c firmware/Inputs/token_inputs.c firmware/Devices/rfid.c firmware/Devices/sd_sector.c
all:
	mkdir -p $(H)
	$(CC) -std=gnu11 -g -O1 -pthread -DST_TICK_HZ=1000 -I$(Q)/include -I$(Q)/ports/posix-qv -I$(AO) -Ifirmware/App -Ifirmware/Devices -Ifirmware/Inputs tests/test_shift_ao.c $(APP) $(Q)/src/qf/*.c $(Q)/ports/posix-qv/qf_port.c -o $(H)/test_shift_ao
	$(H)/test_shift_ao fresh $(H)/sectors.bin
	$(H)/test_shift_ao restart $(H)/sectors.bin
	$(H)/test_shift_ao full $(H)/sectors.bin
	$(H)/test_shift_ao cut $(H)/powercut.bin
	$(H)/test_shift_ao after-cut $(H)/powercut.bin
	$(H)/test_shift_ao during-write $(H)/sectors.bin

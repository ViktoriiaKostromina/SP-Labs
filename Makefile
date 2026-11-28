IMAGE ?= shifttoken-build:lab2
BUILD_ID ?= shift-ao-1
FW_OPTIONS ?=

.PHONY: image build clean qpc

qpc:
	@test -f firmware/Middlewares/QPC/include/qpc.h || git submodule update --init -- firmware/Middlewares/QPC

image:
	@docker image inspect $(IMAGE) >/dev/null 2>&1 || docker build -t $(IMAGE) docker

build: qpc image prepare-sd
	@docker run --rm -v "$(CURDIR):/workspace" -w /workspace \
		--user "$(shell id -u):$(shell id -g)" $(IMAGE) \
		make -C firmware all BUILD_ID=$(BUILD_ID) $(FW_OPTIONS)

clean:
	$(MAKE) -C firmware clean

# Form B: start/restart and UART use the licensed Wokwi extension.
.PHONY: flash monitor
flash monitor:
	@printf '%s\n' 'Open this project in VS Code; F1 > Wokwi: Start Simulator.' 'Firmware: firmware/build/firmware.hex; UART: Wokwi terminal, 115200 8N1.'

.PHONY: test prepare-sd
prepare-sd:
	@python3 tools/create_sd_image.py

test: image test-ao
	@docker run --rm -v "$(CURDIR):/workspace" -w /workspace --user "$(shell id -u):$(shell id -g)" $(IMAGE) python3 tools/check_layers.py
	@docker run --rm -v "$(CURDIR):/workspace" -w /workspace --user "$(shell id -u):$(shell id -g)" $(IMAGE) make -f tests/Makefile all

.PHONY: test-ao
test-ao: qpc image
	@docker run --rm -v "$(CURDIR):/workspace" -w /workspace $(IMAGE) make -f tests/ao.mk

.PHONY: release reset-probe
release:
	$(MAKE) build FW_OPTIONS="BUILD_DIR=build-release RESET_POLICY=release -j8"

reset-probe:
	$(MAKE) build FW_OPTIONS="BUILD_DIR=build-reset-probe RESET_POLICY=probe -j8"

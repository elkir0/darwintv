SHELL := /bin/bash
.DEFAULT_GOAL := help

BOARD ?= pi5
XNU_VERSION ?= xnu-8796.141.3
KERNEL ?= build/kernel.development.bcm2712

.PHONY: help bootstrap check lint test fmt docs loader qemu testpayload hellotv lssync xnu-fetch xnu-patches fetch-dtb refs netboot publish-netboot payload hw-smoke clean

help:
	@echo "DarwinTV"
	@echo "  make bootstrap      install host dependencies in .venv"
	@echo "  make check          lint + tests + docs + shell/C checks"
	@echo "  make loader         build bootloader/build/$(BOARD)/loader8.img"
	@echo "  make qemu           run a loader under QEMU (default BOARD=qemu-raspi4b;"
	@echo "                      BOARD=qemu-virt-dtb boots it the way the Pi firmware does)"
	@echo "  make testpayload    handoff test stub (BOARD=qemu-virt-dtb or pi5; VARIANT=probe,"
	@echo "                      gpu, or gpu-power [pi5 only]; see scripts/mktestpayload.sh)"
	@echo "  make docs           build the MkDocs site"
	@echo "  make xnu-fetch      fetch XNU $(XNU_VERSION) into third_party/xnu"
	@echo "  make xnu-patches    apply patches/ to third_party/xnu"
	@echo "  make clean          remove build output"

bootstrap:
	./scripts/bootstrap.sh

check:
	./scripts/check.sh

lint:
	ruff check .
	ruff format --check .
	shellcheck scripts/*.sh
	clang-format --dry-run --Werror bootloader/src/*.c bootloader/include/*.h

test:
	pytest -q

fmt:
	ruff check --fix .
	ruff format .
	clang-format -i bootloader/src/*.c bootloader/include/*.h

docs:
	mkdocs build --strict

loader:
	$(MAKE) -C bootloader BOARD=$(BOARD)

qemu:
	# Only the qemu-* boards run under QEMU; any other BOARD value keeps the
	# default machine, as before this target took BOARD into account.
	./scripts/run-qemu.sh $(if $(filter qemu-%,$(BOARD)),$(BOARD),qemu-raspi4b)

testpayload:
	./scripts/mktestpayload.sh $(VARIANT)

hellotv:
	$(MAKE) -C tools/hellotv

lssync:
	$(MAKE) -C tools/lssync

xnu-fetch:
	./scripts/fetch-xnu.sh $(XNU_VERSION)

xnu-patches:
	./scripts/apply-patches.sh

fetch-dtb:
	./scripts/fetch-dtb.sh

refs:
	./scripts/fetch-refs.sh

payload:
	./scripts/mkpayload.sh $(KERNEL)

netboot:
	./scripts/make-netboot-dir.sh

publish-netboot: netboot
	./scripts/publish-netboot.sh

hw-smoke:
	./scripts/flash-payload.sh
	./scripts/power-cycle.sh
	./scripts/serial-capture.sh

clean:
	$(MAKE) -C bootloader clean
	rm -rf site .pytest_cache .ruff_cache .mypy_cache

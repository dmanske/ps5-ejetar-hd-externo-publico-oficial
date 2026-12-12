# Compila os dois payloads do PS5.
# Precisa: PS5_PAYLOAD_SDK=~/ps5-payload-sdk e LLVM_CONFIG apontando para um LLVM 15–23
# (ex.: o LLVM 19 oficial para Mac Intel; ver README.md).

ifdef PS5_PAYLOAD_SDK
    include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else
    $(error PS5_PAYLOAD_SDK is undefined)
endif

CFLAGS := -Wall -Werror -O2 -lSceNotification

all: build/ejetar-hd-externo.elf build/verificar-hd-externo.elf

FONTES := src/main.c src/shadowmount.c

build/ejetar-hd-externo.elf: $(FONTES) src/shadowmount.h
	mkdir -p build
	$(CC) $(CFLAGS) -o $@ $(FONTES)

build/verificar-hd-externo.elf: $(FONTES) src/shadowmount.h
	mkdir -p build
	$(CC) $(CFLAGS) -DSO_VERIFICAR -o $@ $(FONTES)

clean:
	rm -rf build

# make                          build (needs PS5_PAYLOAD_SDK)
# make send PS5_HOST=<PS5 IP>   send to elfldr
PS5_PORT ?= 9021
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

gta6-sky-fix-pssr.elf: main.c ptwalk.c ptwalk.h
	$(CC) -Wall -Wextra -Werror -Os -o $@ main.c ptwalk.c

send: gta6-sky-fix-pssr.elf
	$(PS5_DEPLOY) -h $(PS5_HOST) -p $(PS5_PORT) $<

clean:
	rm -f gta6-sky-fix-pssr.elf

.PHONY: send clean

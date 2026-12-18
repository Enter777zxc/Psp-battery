TARGET = battery_hud
OBJS = main.o

CFLAGS = -O2 -G0 -Wall
LDFLAGS = -nostartfiles

BUILD_PRX = 1
USE_KERNEL_LIBS = 1

LIBS = -lpspdisplay_driver -lpsppower_driver -lpspsystemctrl_kernel -lpspkernel

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

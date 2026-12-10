obj-m += chardev.o

KDIR := /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

all:
	make -C $(KDIR) M=$(PWD) modules
	gcc -Wall -o user_app user_app.c

clean:
	make -C $(KDIR) M=$(PWD) clean
	rm -f user_app

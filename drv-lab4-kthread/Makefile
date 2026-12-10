obj-m += kthread_dev.o

KDIR := /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

all:
	make -C $(KDIR) M=$(PWD) modules
	gcc -Wall -o reader reader.c

clean:
	make -C $(KDIR) M=$(PWD) clean
	rm -f reader

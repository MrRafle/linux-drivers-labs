obj-m += netdemo.o

KDIR := /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

all:
	make -C $(KDIR) M=$(PWD) modules
	gcc -Wall -o rawexample rawexample.c

clean:
	make -C $(KDIR) M=$(PWD) clean
	rm -f rawexample

obj-m += ringbuf.o

KDIR := /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

all:
	make -C $(KDIR) M=$(PWD) modules
	gcc -Wall -o writer writer.c
	gcc -Wall -o reader reader.c

clean:
	make -C $(KDIR) M=$(PWD) clean
	rm -f writer reader

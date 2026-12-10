obj-m += pci_net.o

KDIR := /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

all:
	make -C $(KDIR) M=$(PWD) modules
	gcc -Wall -o reader_mmap reader_mmap.c

clean:
	make -C $(KDIR) M=$(PWD) clean
	rm -f reader_mmap

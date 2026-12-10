# Linux Kernel Drivers Lab

A collection of Linux kernel modules developed as part of the "Device Drivers" course.
Each lab builds upon the previous one, progressively covering core kernel subsystems.

## Labs Overview

| # | Topic | Key Concepts |
|---|-------|--------------|
| 1 | Hello World | Loadable modules, `insmod`/`rmmod`, `printk`, `dmesg` |
| 2 | Character Device + ioctl | `file_operations`, `copy_to_user`, `ioctl`, udev auto-creation |
| 3 | Blocking I/O | `wait_queue`, `mutex`, `O_NONBLOCK`, ring buffer |
| 4 | Kernel Thread | `kthread_run`, `private_data`, `module_param`, per-process buffers |
| 5 | Network Driver | `net_device`, `sk_buff`, `ndo_start_xmit`, `ether_setup`, raw sockets |
| 6 | PCI Driver | `pci_driver`, `probe`/`remove`, `ioremap`, BAR, `request_mem_region` |
| 7 | PCI + Network | PCI driver registers a network interface, reads MAC from hardware |
| 8 | PCI + Char + Net + mmap | Full stack: PCI registers both net and char devices, `mmap` exposes BAR2 to user-space |

## Environment

- **Host:** Lenovo ThinkPad L520
- **OS:** Kali Linux (kernel 7.2.15+kali-amd64)
- **Target NIC:** Realtek RTL8111/8168 PCI Express Gigabit Ethernet (`10ec:8168`)

## Build & Run

Each lab is self-contained. To build a lab:

```bash
cd lab<N>-<topic>
make
sudo insmod <module>.ko
# ... run tests ...
sudo rmmod <module>
```

## Notes

- All modules are GPL-licensed
- Built against running kernel headers (`/lib/modules/$(uname -r)/build`)
- Tested on real hardware (no QEMU/emulation)
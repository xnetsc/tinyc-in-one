.text
.globl __tinycplat_pci_rv_fence
__tinycplat_pci_rv_fence:
 fence rw, rw
 ret

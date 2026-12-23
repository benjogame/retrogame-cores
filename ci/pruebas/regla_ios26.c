// Regla de iPadOS 26 (TXM): vm_protect no puede volver ejecutable una página. Se carga con DYLD_INSERT_LIBRARIES,
// porque el simulador, al correr sobre macOS, es más permisivo que el iPad.
#include <mach/mach.h>
#include <stdio.h>
static kern_return_t rule_vm_protect(vm_map_t task, vm_address_t addr, vm_size_t size, boolean_t set_max, vm_prot_t prot) {
    if (prot & VM_PROT_EXECUTE) {
        fprintf(stderr, "[regla iPadOS 26] memoria ejecutable negada: %lu bytes\n", (unsigned long)size);
        vm_protect(task, addr, size, set_max, VM_PROT_READ);
        return KERN_PROTECTION_FAILURE;
    }
    return vm_protect(task, addr, size, set_max, prot);
}
__attribute__((used, section("__DATA,__interpose"))) static struct { const void *new_fn, *old_fn; } rules[] = {
    { (const void *)rule_vm_protect, (const void *)vm_protect },
};

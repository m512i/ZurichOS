/* ZurichOS - System Information
 * Detects CPU (via CPUID), GPU (via PCI), and RAM (via PMM).
 * Works on real hardware — no emulator-specific tricks.
 */

#include <kernel/sysinfo.h>
#include <drivers/pci.h>
#include <mm/pmm.h>
#include <string.h>

static sysinfo_cpu_t cpu;
static sysinfo_gpu_t gpu;



static inline void cpuid(uint32_t leaf,
                         uint32_t *eax, uint32_t *ebx,
                         uint32_t *ecx, uint32_t *edx)
{
    __asm__ volatile("cpuid"
        : "=a"(*eax), "=b"(*ebx), "=c"(*ecx), "=d"(*edx)
        : "a"(leaf), "c"(0));
}

static void detect_cpu(void)
{
    uint32_t eax, ebx, ecx, edx;

    memset(&cpu, 0, sizeof(cpu));

    
    cpuid(0, &eax, &ebx, &ecx, &edx);
    *(uint32_t *)&cpu.vendor[0] = ebx;
    *(uint32_t *)&cpu.vendor[4] = edx;
    *(uint32_t *)&cpu.vendor[8] = ecx;
    cpu.vendor[12] = '\0';

    
    cpuid(1, &eax, &ebx, &ecx, &edx);
    cpu.stepping = eax & 0xF;
    cpu.model    = (eax >> 4) & 0xF;
    cpu.family   = (eax >> 8) & 0xF;
    
    if (cpu.family == 6 || cpu.family == 15) {
        cpu.model += ((eax >> 16) & 0xF) << 4;
    }
    if (cpu.family == 15) {
        cpu.family += (eax >> 20) & 0xFF;
    }
    cpu.features_edx = edx;
    cpu.features_ecx = ecx;

    
    cpuid(0x80000000, &eax, &ebx, &ecx, &edx);
    if (eax >= 0x80000004) {
        cpu.has_brand = 1;
        
        uint32_t *brand = (uint32_t *)cpu.brand;
        cpuid(0x80000002, &brand[0], &brand[1], &brand[2], &brand[3]);
        cpuid(0x80000003, &brand[4], &brand[5], &brand[6], &brand[7]);
        cpuid(0x80000004, &brand[8], &brand[9], &brand[10], &brand[11]);
        cpu.brand[48] = '\0';

        
        char *p = cpu.brand;
        while (*p == ' ') p++;
        if (p != cpu.brand) {
            int len = strlen(p);
            memmove(cpu.brand, p, len + 1);
        }
    } else {
        cpu.has_brand = 0;
        
        strncpy(cpu.brand, cpu.vendor, 48);
    }
}



static const char *gpu_vendor_name(uint16_t vid)
{
    switch (vid) {
    case 0x10DE: return "NVIDIA";
    case 0x1002: return "AMD/ATI";
    case 0x8086: return "Intel";
    case 0x1234: return "Bochs/QEMU";
    case 0x15AD: return "VMware";
    case 0x1AF4: return "VirtIO";
    case 0x80EE: return "VirtualBox";
    case 0x1A03: return "ASPEED";
    case 0x102B: return "Matrox";
    case 0x5333: return "S3 Graphics";
    default:     return "Unknown";
    }
}

static void detect_gpu(void)
{
    memset(&gpu, 0, sizeof(gpu));

    
    uint32_t count = pci_get_device_count();
    for (uint32_t i = 0; i < count; i++) {
        pci_device_t *dev = pci_get_device(i);
        if (!dev) continue;
        if (dev->class_code == PCI_CLASS_DISPLAY) {
            gpu.found = 1;
            gpu.vendor_id = dev->vendor_id;
            gpu.device_id = dev->device_id;
            strncpy(gpu.vendor_name, gpu_vendor_name(dev->vendor_id), 31);
            gpu.vendor_name[31] = '\0';

            
            char hex[8];
            strncpy(gpu.device_name, gpu.vendor_name, 32);
            strcat(gpu.device_name, " GPU [");

            
            static const char hx[] = "0123456789ABCDEF";
            hex[0] = hx[(dev->vendor_id >> 12) & 0xF];
            hex[1] = hx[(dev->vendor_id >> 8) & 0xF];
            hex[2] = hx[(dev->vendor_id >> 4) & 0xF];
            hex[3] = hx[dev->vendor_id & 0xF];
            hex[4] = '\0';
            strcat(gpu.device_name, hex);
            strcat(gpu.device_name, ":");
            hex[0] = hx[(dev->device_id >> 12) & 0xF];
            hex[1] = hx[(dev->device_id >> 8) & 0xF];
            hex[2] = hx[(dev->device_id >> 4) & 0xF];
            hex[3] = hx[dev->device_id & 0xF];
            hex[4] = '\0';
            strcat(gpu.device_name, hex);
            strcat(gpu.device_name, "]");
            return;
        }
    }

    
    strncpy(gpu.vendor_name, "None", 31);
    strncpy(gpu.device_name, "No display adapter found", 63);
}



void sysinfo_init(void)
{
    detect_cpu();
    detect_gpu();
}

const sysinfo_cpu_t *sysinfo_get_cpu(void)
{
    return &cpu;
}

const sysinfo_gpu_t *sysinfo_get_gpu(void)
{
    return &gpu;
}

uint32_t sysinfo_get_ram_mb(void)
{
    return pmm_get_total_memory() / (1024 * 1024);
}

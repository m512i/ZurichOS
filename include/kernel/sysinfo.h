#ifndef _KERNEL_SYSINFO_H
#define _KERNEL_SYSINFO_H

#include <stdint.h>


typedef struct {
    char vendor[16];        
    char brand[52];         
    uint32_t family;
    uint32_t model;
    uint32_t stepping;
    uint32_t features_edx;  
    uint32_t features_ecx;  
    int has_brand;          
} sysinfo_cpu_t;


typedef struct {
    uint16_t vendor_id;
    uint16_t device_id;
    char vendor_name[32];   
    char device_name[64];   
    int found;
} sysinfo_gpu_t;

void sysinfo_init(void);
const sysinfo_cpu_t *sysinfo_get_cpu(void);
const sysinfo_gpu_t *sysinfo_get_gpu(void);
uint32_t sysinfo_get_ram_mb(void);

#endif

#ifndef SSDP_H
#define SSDP_H

#include <stdint.h>
#include <limits.h>

int discover_services(int fd);
void stop_discover_services(int fd);
int start_discover_services();
int get_service_data(char *location);
int get_service_data_xml(int fd);
void deinit_device();

#endif /* SSDP_H */
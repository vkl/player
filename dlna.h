#ifndef DLNA_H
#define DLNA_H

#include "ssdp.h"

int get_service_data(struct Device *dev);
int get_service_data_xml(int fd, struct Device **dev);

#endif /* DLNA_H */
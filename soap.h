#ifndef _SOAP_H
#define _SOAP_H

#include "ssdp.h"

int send_soap_request(const struct Device *device);
int parse_soap_response(int fd, struct Device **dev);

#endif

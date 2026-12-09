/* rig.h - the ccasvc acceptance rig's surface to the
 * payload: register a realm image under a name (the service
 * side's custody, bound to memory), and read back how many
 * images the component opened and closed. */
#ifndef CCASVC_RIG_H
#define CCASVC_RIG_H

#include <stdint.h>

void ccasvc_rig_add_image(const char *name, const uint8_t *base,
                          uint64_t size);

extern unsigned ccasvc_rig_opens;
extern unsigned ccasvc_rig_closes;

#endif /* CCASVC_RIG_H */

#ifndef ALARM_H
#define ALARM_H

#include <zephyr/kernel.h>

typedef enum {
    ALARM_NONE  = 0,
    ALARM_GAS   = BIT(0),
    ALARM_HEART = BIT(1),
    ALARM_FALL  = BIT(2),
} alarm_type_t;

typedef enum {
    ALARM_SEVERITY_WARNING  = 0,
    ALARM_SEVERITY_CRITICAL = 1,
} alarm_severity_t;

int          alarm_init(void);
void         alarm_set(alarm_type_t type, alarm_severity_t severity);
void         alarm_clear(alarm_type_t type);
alarm_type_t alarm_get_active(void);

#endif /* ALARM_H */
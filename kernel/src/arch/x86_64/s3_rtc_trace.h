#ifndef SRVROS_S3_RTC_TRACE_H
#define SRVROS_S3_RTC_TRACE_H

/* Values are units digits in the inactive BCD seconds-alarm register. */
#define S3_RTC_QUIESCED 0
#define S3_RTC_REQUEST 1
#define S3_RTC_IN_PLACE 2
#define S3_RTC_REAL 3
#define S3_RTC_PROTECTED 4
#define S3_RTC_LONG 5
#define S3_RTC_STACK 6
#define S3_RTC_CLOCK 7
#define S3_RTC_WAK 8
#define S3_RTC_USB 9

#endif

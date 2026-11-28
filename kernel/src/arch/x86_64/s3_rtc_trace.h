#ifndef SRVROS_S3_RTC_TRACE_H
#define SRVROS_S3_RTC_TRACE_H

/* The wake assembly writes only the first BCD decimal group. C also
 * uses the second and third groups for post-wake recovery. */
#define S3_RTC_QUIESCED 0
#define S3_RTC_REQUEST 1
#define S3_RTC_IN_PLACE 2
#define S3_RTC_REAL 3
#define S3_RTC_PROTECTED 4
#define S3_RTC_LONG 5
#define S3_RTC_STACK 6
#define S3_RTC_CLOCK 7
#define S3_RTC_WALL_ENTER 8
#define S3_RTC_WALL_RETURN 9
#define S3_RTC_EHCI_ENTER 10
#define S3_RTC_EHCI_READY 11
#define S3_RTC_EHCI_REFUSED 12
#define S3_RTC_SCI_ENTER 13
#define S3_RTC_SCI_ROUTE 14
#define S3_RTC_SCI_READY 15
#define S3_RTC_SCI_REFUSED 16
#define S3_RTC_WAK_ENTER 17
#define S3_RTC_WAK_DETAIL 18
#define S3_RTC_WAK_RETURN 28
#define S3_RTC_USB 29

#endif

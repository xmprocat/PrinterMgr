/*
 * devd_log.h — 库日志级别与日志回调定义（发现库与发布库共用）。
 */

#ifndef DEVD_LOG_H
#define DEVD_LOG_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum devd_log_level {
    DEVD_LOG_ERROR = 0,
    DEVD_LOG_WARN = 1,
    DEVD_LOG_INFO = 2,
    DEVD_LOG_DEBUG = 3
} devd_log_level_t;

/* 日志回调：message 仅在回调期间有效。 */
typedef void (*devd_log_callback)(devd_log_level_t level,
                                  const char *message,
                                  void *userdata);

#ifdef __cplusplus
}
#endif

#endif /* DEVD_LOG_H */

/*
 * devd_export.h — 公共符号导出宏。
 *
 * 静态库/静态链接时 DEVD_API 为空；
 * 构建动态库（Windows）时由 DEVD_SHARED_BUILD 展开为 dllexport；
 * 链接动态库的上层应用定义 DEVD_SHARED_USE 展开为 dllimport。
 */

#ifndef DEVD_EXPORT_H
#define DEVD_EXPORT_H

#if defined(_WIN32)
#  if defined(DEVD_SHARED_BUILD)
#    define DEVD_API __declspec(dllexport)
#  elif defined(DEVD_SHARED_USE)
#    define DEVD_API __declspec(dllimport)
#  else
#    define DEVD_API
#  endif
#else
#  define DEVD_API
#endif

#endif /* DEVD_EXPORT_H */

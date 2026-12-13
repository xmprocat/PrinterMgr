/*
 * devdserver 版本与 changelog（仅记录 devdserver）。
 *
 * 1.1.0 (2026-12-13)
 *   - 集成 cJSON 1.7.19（MIT License，源码内嵌），新增 JSON 配置文件。
 *   - Linux 默认 /etc/devds_info.json；其他平台默认可执行文件同目录的
 *     devds_info.json；支持 -c/--config 指定路径。
 *   - 配置文件顶层键（如 OpenWrt、CatRoute2）与系统 hostname 匹配，
 *     选中对应配置段；register.types 决定发布服务类型，txtver、
 *     base.class、sub.class、devices.attr 与 services.* 写入 TXT。
 *   - 配置缺失或 hostname 未匹配时回退内置默认值；显式指定的配置
 *     文件不存在或 JSON 无效时启动失败。
 *   - 默认 TXT 的 manufacturer 固定为 laomao。
 *   - model 默认依次读取 /sys/class/dmi/id/product_name、
 *     /proc/device-tree/model，均取不到时回退 miaomiao。
 *   - 启动成功后把实际生效的配置写入 /tmp/devds_info.json
 *     （Windows 为系统临时目录）。
 *   - base.class 未配置时使用平台名默认值（linux/windows/macos/android）。
 *   - 新增 mcast.list（组播网卡）、ucast.list（只处理单播的网卡）、
 *     ka.times（组播保活间隔秒数）、mac.ifname（设备 MAC 来源网卡）。
 *   - txtver 缺失/空白/无效时默认 1.0，并始终写入 TXT。
 *
 * 1.0.0 (2026-12-11)
 *   - 初始版本：发布 _ydevds._udp.local 服务。
 *   - 固定服务类型/端口/实例名/TXT，支持 --address 指定发布地址。
 *   - 默认 syslog 日志，支持 --stdout 与 --log-level。
 *   - 版本号独立于 libdevd。
 */

#ifndef DEVD_SERVER_VERSION_H
#define DEVD_SERVER_VERSION_H

#define DEVD_SERVER_VERSION "1.1.0"

#endif /* DEVD_SERVER_VERSION_H */

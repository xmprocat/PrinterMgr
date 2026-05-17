# PrinterMgr

Printer Manager for OpenWrt / iStoreOS 24.10+. 打印机管理插件。

A complete printer management solution integrating CUPS print server, CUPS-PDF virtual printer, and Samba printer sharing with LuCI web configuration.

---

## Packages

| Package | Description |
|---------|-------------|
| `cups` | CUPS 2.4.16 print server (cupsd) with USB printer support |
| `cups-pdf` | CUPS-PDF 3.0.3 virtual printer backend (PDF writer via GhostScript) |
| `luci-app-PrinterMgr` | LuCI web management interface (4 tabs, full Chinese i18n) |
| `samba4-printer` | Samba 4.18.11 with printer sharing support (smbd, [printers], [print$]) |

## LuCI Web Interface

| Tab | URL | Function |
|-----|-----|----------|
| CUPS Settings | `/admin/services/printermgr/cupsd-settings` | CUPS daemon config: ports, performance, jobs, logging, ACL |
| PDF Settings | `/admin/services/printermgr/cups-pdf-settings` | CUPS-PDF backend config: paths, filenames, security, conversion |
| Samba Settings | `/admin/services/printermgr/samba4-settings` | Samba shares, printer spool, driver deployment |
| Status | `/admin/services/printermgr/status` | Service status panel (CUPS + Samba) with enable/disable |

### Dependency Chain

```
luci-app-PrinterMgr
  → cups               (cupsd daemon + libcups)
  → cups-pdf           (PDF virtual printer backend)
  → samba4-printer-server (smbd + printer sharing)
  → kmod-usb-printer   (USB printer device driver)
  → kmod-usb2          (EHCI USB host controller)
  → luci-compat        (Lua CBI compatibility for OpenWrt 24.10)
```

## Usage

### 1. Add to OpenWrt SDK feeds

```bash
echo "src-git PrinterMgr https://github.com/xmprocat/PrinterMgr.git;main" >> feeds.conf.default
```

### 2. Enable in menuconfig

```
make menuconfig
# LuCI → 3. Applications → luci-app-PrinterMgr
```

All dependencies (cups, cups-pdf, samba4-printer-server, kmod-usb-*) will be auto-selected.

### 3. Build & Install

```bash
make package/feeds/PrinterMgr/luci-app-PrinterMgr/compile V=s
```

Or build the full firmware:
```bash
make V=s -j$(nproc)
```

## License

- CUPS: Apache 2.0 / GPL v2 (Apple Inc.)
- CUPS-PDF: GPL v2 (Volker C. Behr)
- Samba: GPL v3
- LuCI app: Apache 2.0

---

## 中文说明

### 软件包

| 包名 | 说明 |
|------|------|
| `cups` | CUPS 2.4.16 打印服务守护进程，含 USB 打印机支持 |
| `cups-pdf` | CUPS-PDF 3.0.3 虚拟打印机后端，通过 GhostScript 将打印作业转为 PDF |
| `luci-app-PrinterMgr` | LuCI Web 管理界面，4 个标签页，完整中文翻译 |
| `samba4-printer` | Samba 4.18.11，支持打印机共享（smbd、[printers]、[print$]） |

### LuCI 界面

| 标签页 | URL | 功能 |
|--------|-----|------|
| CUPS 设置 | `/admin/services/printermgr/cupsd-settings` | CUPS 守护进程配置：端口、性能、作业、日志、访问控制 |
| PDF 设置 | `/admin/services/printermgr/cups-pdf-settings` | CUPS-PDF 后端配置：路径、文件命名、安全、PDF 转换 |
| Samba 设置 | `/admin/services/printermgr/samba4-settings` | Samba 共享管理、打印机假脱机、驱动部署 |
| 状态 | `/admin/services/printermgr/status` | 服务状态面板（CUPS + Samba），一键启停 |

### 依赖链

选中 `luci-app-PrinterMgr` 后会自动启用：
- `cups` — CUPS 打印服务
- `cups-pdf` — PDF 虚拟打印机
- `samba4-printer-server` — Samba 打印共享
- `kmod-usb-printer` — USB 打印机内核模块
- `kmod-usb2` — USB 2.0 控制器驱动
- `luci-compat` — OpenWrt 24.10 Lua 兼容层

### 使用方法

1. 将本仓库添加到 OpenWrt SDK 的 `feeds.conf.default`
2. `./scripts/feeds update -a && ./scripts/feeds install -a`
3. `make menuconfig` 中勾选 LuCI → Applications → luci-app-PrinterMgr
4. `make V=s` 编译

### 注意

- CUPS-PDF 运行时需要 GhostScript (`gs`)，请确保目标系统已安装
- USB 打印机需要目标设备有 USB 主机端口
- 中文界面默认启用，语言包 `luci-i18n-PrinterMgr-zh-cn` 会自动安装

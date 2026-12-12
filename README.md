# PrinterMgr

Printer Manager for OpenWrt / iStoreOS 24.10+. 打印机管理插件。

A complete printer management solution integrating CUPS print server and CUPS-PDF virtual printer with LuCI web configuration.

---

## Packages

| Package | Description |
|---------|-------------|
| `cups-printermgr` | CUPS 2.4.21 print server (cupsd) with USB printer support |
| `cups-pdf` | CUPS-PDF 3.0.3 virtual printer backend (PDF writer via GhostScript) |
| `luci-app-PrinterMgr` | LuCI web management interface (3 tabs, full Chinese i18n) |
| `hplip-printer` | HPLIP 3.26.10 hpps filter + PostScript PPD for HP LaserJet Pro M402/M403 (incl. M403d) |

## LuCI Web Interface

| Tab | URL | Function |
|-----|-----|----------|
| CUPS Settings | `/admin/services/printermgr/cupsd-settings` | CUPS daemon config: ports, performance, jobs, logging, ACL |
| PDF Settings | `/admin/services/printermgr/cups-pdf-settings` | CUPS-PDF backend config: paths, filenames, security, conversion |
| Status | `/admin/services/printermgr/status` | Service status panel (CUPS) with enable/disable |

### Dependency Chain

```
luci-app-PrinterMgr
  → cups-printermgr    (cupsd daemon + libcups)
  → cups-pdf           (PDF virtual printer backend)
  → hplip-printer      (hpps filter + M402/M403 PostScript PPD)
  → kmod-usb-printer   (USB printer device driver)
  → kmod-usb2          (EHCI USB host controller)
  → luci-compat        (Lua CBI compatibility for OpenWrt 24.10)
```

The CUPS packages are renamed to `cups-printermgr` / `libcups-printermgr` so they
do not clash with the `libcups` package from the standard packages feed.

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

All dependencies (cups-printermgr, cups-pdf, hplip-printer, kmod-usb-*) will be auto-selected.

### 3. Build & Install

```bash
make package/feeds/PrinterMgr/luci-app-PrinterMgr/compile V=s
```

Or build the full firmware:
```bash
make V=s -j$(nproc)
```

## Printing (HP LaserJet Pro M403d)

The bundled `hplip-printer` package provides the official PostScript PPD and
the `hpps` CUPS filter for the HP LaserJet Pro M402/M403 series.

1. Connect the printer via USB and make sure the device node `/dev/usb/lp0` exists.
2. Open the CUPS web interface at `http://<router-ip>:631`.
3. Add the printer and select the PPD **HP LaserJet Pro M402-M403 Postscript (recommended)**.
4. From other machines, add the shared printer over IPP:
   `http://<router-ip>:631/printers/USB`. On Windows, use the HP Universal
   PostScript driver (or any HP LaserJet PostScript driver) as the client driver.

Print jobs follow this chain: `client -> cupsd -> pstops -> hpps -> usb backend -> printer`.

The CUPS web interface is available in Simplified Chinese when the browser
requests `zh-CN` (templates are installed in `/usr/share/cups/templates/zh_CN`).

## License

- CUPS: Apache 2.0 / GPL v2 (Apple Inc.)
- CUPS-PDF: GPL v2 (Volker C. Behr)
- LuCI app: Apache 2.0

---

## 中文说明

### 软件包

| 包名 | 说明 |
|------|------|
| `cups-printermgr` | CUPS 2.4.21 打印服务守护进程，含 USB 打印机支持 |
| `cups-pdf` | CUPS-PDF 3.0.3 虚拟打印机后端，通过 GhostScript 将打印作业转为 PDF |
| `luci-app-PrinterMgr` | LuCI Web 管理界面，3 个标签页，完整中文翻译 |
| `hplip-printer` | HPLIP 3.26.10 的 hpps filter 及 HP LaserJet Pro M402/M403（含 M403d）PostScript 驱动 PPD |

### LuCI 界面

| 标签页 | URL | 功能 |
|--------|-----|------|
| CUPS 设置 | `/admin/services/printermgr/cupsd-settings` | CUPS 守护进程配置：端口、性能、作业、日志、访问控制 |
| PDF 设置 | `/admin/services/printermgr/cups-pdf-settings` | CUPS-PDF 后端配置：路径、文件命名、安全、PDF 转换 |
| 状态 | `/admin/services/printermgr/status` | 服务状态面板（CUPS），一键启停 |

### 依赖链

选中 `luci-app-PrinterMgr` 后会自动启用：
- `cups-printermgr` — CUPS 打印服务
- `cups-pdf` — PDF 虚拟打印机
- `hplip-printer` — HP M403d 打印驱动（PostScript PPD + hpps filter）
- `kmod-usb-printer` — USB 打印机内核模块
- `kmod-usb2` — USB 2.0 控制器驱动
- `luci-compat` — OpenWrt 24.10 Lua 兼容层

> 工程内的 CUPS 包重命名为 `cups-printermgr` / `libcups-printermgr`，避免与标准 packages feed 中的 `libcups` 冲突。

### 使用方法

1. 将本仓库添加到 OpenWrt SDK 的 `feeds.conf.default`
2. `./scripts/feeds update -a && ./scripts/feeds install -a`
3. `make menuconfig` 中勾选 LuCI → Applications → luci-app-PrinterMgr
4. `make V=s` 编译

### 打印共享（HP LaserJet Pro M403d）

`hplip-printer` 包提供 HP LaserJet Pro M402/M403 系列的官方 PostScript PPD 和 `hpps` CUPS filter。

1. USB 连接打印机，确认设备节点 `/dev/usb/lp0` 存在。
2. 打开 CUPS Web 管理界面：`http://<路由器IP>:631`。
3. 添加打印机，选择 PPD **HP LaserJet Pro M402-M403 Postscript (recommended)**。
4. 其他设备通过 IPP 共享打印：`http://<路由器IP>:631/printers/USB`。Windows 客户端建议使用 HP Universal PostScript 驱动（或对应 HP LaserJet PostScript 驱动）。

打印任务处理链路：`客户端 → cupsd → pstops → hpps → usb backend → 打印机`。

浏览器语言为中文时，CUPS Web 界面会自动切换为简体中文（模板位于 `/usr/share/cups/templates/zh_CN`）。

### 注意

- CUPS-PDF 运行时需要 GhostScript (`gs`)，请确保目标系统已安装
- USB 打印机需要目标设备有 USB 主机端口
- 中文界面默认启用，语言包 `luci-i18n-PrinterMgr-zh-cn` 会自动安装

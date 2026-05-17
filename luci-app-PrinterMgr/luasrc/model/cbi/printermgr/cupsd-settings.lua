-- Copyright (C) 2018 dz <dingzhong110@gmail.com>
-- mod by 2021-2022  sirpdboy  <herboy2008@gmail.com> https://github.com/sirpdboy/luci-app-cupsd
-- mod by 2026-  xmprocat  <y6518@live.com> https://github.com/xmprocat/PrinterMgr

local m = Map("cupsd", translate("Printer Manager"))
m.description = translate("Printer Manager is used to manage the CUPS printing service and Samba printing/sharing service.")

-- =================== 基本设置 ===================
local s1 = m:section(TypedSection, "cupsd", translate("Basic Settings"))
s1.addremove = false
s1.anonymous = true

local o = s1:option(Flag, "enabled", translate("Enable CUPS"))
o.default = 0

o = s1:option(Value, "port",
    translate("Web Management Port"),
    translate("You can set any unused port. It does not affect the internal operation of CUPS.")
)
o.datatype = "uinteger"
o.default = 631
o:depends("enabled", "1")

o = s1:option(Value, "listen_addr",
    translate("Listen Address"),
    translate("The address and port that CUPS listens on. Use *:631 to listen on all interfaces, or localhost:631 for local only.")
)
o.datatype = "string"
o.default = "*:631"
o:depends("enabled", "1")

o = s1:option(Flag, "browsing",
    translate("Enable Browsing"),
    translate("Enable network printer discovery via CUPS browsing protocol.")
)
o.default = 1
o:depends("enabled", "1")

o = s1:option(ListValue, "default_auth_type",
    translate("Default Auth Type"),
    translate("The default authentication type for CUPS. Basic uses username/password authentication.")
)
o:value("Basic", translate("Basic"))
o:value("Digest", translate("Digest"))
o:value("Negotiate", translate("Negotiate"))
o.default = "Basic"
o:depends("enabled", "1")

-- =================== 服务性能 ===================
local s2 = m:section(TypedSection, "cupsd", translate("Server Performance"))
s2.addremove = false
s2.anonymous = true

o = s2:option(Value, "max_clients",
    translate("Max Clients"),
    translate("Maximum number of simultaneous client connections. Recommended: 100.")
)
o.datatype = "uinteger"
o.default = 100

o = s2:option(Value, "timeout",
    translate("Timeout"),
    translate("Client connection timeout in seconds. Connections idle longer than this will be closed.")
)
o.datatype = "uinteger"
o.default = 300

o = s2:option(Flag, "keep_alive",
    translate("Keep Alive"),
    translate("Enable HTTP keep-alive to reuse connections for multiple requests, reducing overhead.")
)
o.default = 1

o = s2:option(Value, "max_keep_alive_requests",
    translate("Max Keep Alive Requests"),
    translate("Maximum number of requests per keep-alive connection. Set to 0 for unlimited.")
)
o.datatype = "uinteger"
o.default = 0
o:depends("keep_alive", "1")

o = s2:option(Value, "rip_cache",
    translate("RIP Cache"),
    translate("Raster Image Processor cache size. Use 'm' for MB, e.g. 128m. Larger cache improves raster rendering performance.")
)
o.datatype = "string"
o.default = "128m"

o = s2:option(Value, "filter_limit",
    translate("Filter Limit"),
    translate("Maximum number of concurrent filter processes. Filters convert print jobs to printer-ready formats.")
)
o.datatype = "uinteger"
o.default = 8

-- =================== 作业管理 ===================
local s3 = m:section(TypedSection, "cupsd", translate("Job Management"))
s3.addremove = false
s3.anonymous = true

o = s3:option(Value, "max_jobs",
    translate("Max Jobs"),
    translate("Maximum number of queued print jobs. Older jobs will be removed when this limit is exceeded.")
)
o.datatype = "uinteger"
o.default = 500

o = s3:option(Value, "job_retry",
    translate("Job Retry"),
    translate("Number of times to retry a failed print job before giving up.")
)
o.datatype = "uinteger"
o.default = 3

o = s3:option(Value, "job_retry_interval",
    translate("Job Retry Interval"),
    translate("Interval in seconds between job retry attempts.")
)
o.datatype = "uinteger"
o.default = 30

o = s3:option(Flag, "preserve_job_files",
    translate("Preserve Job Files"),
    translate("Keep print job files on disk after the job completes. Disable to automatically clean up finished jobs.")
)
o.default = 0

-- =================== 日志设置 ===================
local s4 = m:section(TypedSection, "cupsd", translate("Logging Settings"))
s4.addremove = false
s4.anonymous = true

o = s4:option(ListValue, "log_level",
    translate("Log Level"),
    translate("Log verbosity level. 'info' is recommended for normal operation. Use 'debug' only for troubleshooting.")
)
o:value("debug", translate("Debug"))
o:value("info", translate("Info"))
o:value("warn", translate("Warn"))
o:value("error", translate("Error"))
o:value("none", translate("None"))
o.default = "info"

o = s4:option(Value, "access_log",
    translate("Access Log"),
    translate("Path to the access log file. Records all HTTP requests to the CUPS server.")
)
o.datatype = "string"
o.default = "/var/log/cups/access_log"

o = s4:option(Value, "error_log",
    translate("Error Log"),
    translate("Path to the error log file. Records server errors and important operational messages.")
)
o.datatype = "string"
o.default = "/var/log/cups/error_log"

o = s4:option(Value, "page_log",
    translate("Page Log"),
    translate("Path to the page log file. Records every printed page for accounting purposes.")
)
o.datatype = "string"
o.default = "/var/log/cups/page_log"

o = s4:option(Value, "max_log_size",
    translate("Max Log Size"),
    translate("Maximum log file size in KB. Logs are rotated when this size is reached.")
)
o.datatype = "uinteger"
o.default = 10240

-- =================== 访问控制 ===================
local s5 = m:section(TypedSection, "cupsd", translate("Access Control"))
s5.addremove = false
s5.anonymous = true

o = s5:option(Value, "allow_network",
    translate("Allowed Network"),
    translate("Network range allowed to access CUPS web interface and submit print jobs. Format: 192.168.1.0/24. Leave empty to allow local only.")
)
o.datatype = "cidr4"
o.placeholder = translate("e.g. 192.168.1.0/24")

o = s5:option(Flag, "share_printers",
    translate("Share Printers"),
    translate("Allow network clients to discover and print to shared printers. Disable to restrict printing to localhost only.")
)
o.default = 1

return m

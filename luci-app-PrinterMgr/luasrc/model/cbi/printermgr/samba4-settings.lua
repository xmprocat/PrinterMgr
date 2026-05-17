-- Copyright (C) 2026  xmprocat  <y6518@live.com> https://github.com/xmprocat/PrinterMgr
-- Reference: luci-app-samba4, OpenWrt LuCI team

local m = Map("samba4", translate("Samba Printer & Share Settings"))
m.description = translate("Manage Samba network shares, printer sharing, and Windows printer driver download support.")

-- =================== 通用设置 ===================
local s1 = m:section(TypedSection, "samba", translate("General Settings"))
s1.addremove = false
s1.anonymous = true

local o = s1:option(Value, "workgroup",
    translate("Workgroup"),
    translate("The Windows workgroup or NT domain name. Must match the workgroup of your Windows clients.")
)
o.placeholder = "WORKGROUP"
o.rmempty = false

o = s1:option(Value, "description",
    translate("Description"),
    translate("Server description string shown in Windows network neighborhood.")
)
o.placeholder = "Samba on OpenWrt"

o = s1:option(Value, "charset",
    translate("Character Set"),
    translate("Character encoding used internally by Samba. UTF-8 is recommended for multi-language environments.")
)
o.placeholder = "UTF-8"
o.rmempty = false

o = s1:option(Flag, "enable_extra_tuning",
    translate("Enable extra Tuning"),
    translate("Enable community-driven tuning parameters that may improve write speeds and WiFi operation. Not recommended if multiple clients write to the same files simultaneously.")
)
o.default = 0

o = s1:option(Flag, "disable_async_io",
    translate("Force synchronous I/O"),
    translate("On lower-end devices, forcing synchronous I/O instead of the default asynchronous may increase speeds.")
)
o.default = 0

o = s1:option(Flag, "macos",
    translate("Enable macOS compatible shares"),
    translate("Enables Apple's AAPL extension globally and adds macOS compatibility options to all shares.")
)
o.default = 0

o = s1:option(Flag, "allow_legacy_protocols",
    translate("Allow legacy (insecure) protocols"),
    translate("Allow legacy SMBv1/Lanman connections for older devices without SMBv2.1/3 support.")
)
o.default = 0

-- =================== 打印机假脱机共享 ===================
local s2 = m:section(TypedSection, "samba", translate("Printer Spool Share [printers]"),
    translate("Windows clients send print jobs to this share. Samba spools them before passing to CUPS."))
s2.addremove = false
s2.anonymous = true

o = s2:option(Value, "print_spool_path",
    translate("Spool Directory"),
    translate("Path where Samba temporarily stores print jobs before processing. Must be writable by the samba user.")
)
o.placeholder = "/srv/samba/print_spool"
o.default = "/srv/samba/print_spool"

o = s2:option(Flag, "print_spool_browseable",
    translate("Browseable"),
    translate("Whether the spool share appears in network browse lists. Usually set to No for printer spools.")
)
o.default = 0

o = s2:option(Flag, "print_spool_guest_ok",
    translate("Allow Guests"),
    translate("Allow guest access to the printer spool without authentication. Disable for security in most setups.")
)
o.default = 0

o = s2:option(Value, "print_spool_create_mask",
    translate("Create Mask"),
    translate("File permission mask for spool files created by Samba. 0700 restricts access to the owner only.")
)
o.placeholder = "0700"
o.default = "0700"
o.rmempty = false

-- =================== 打印机驱动共享 ===================
local s3 = m:section(TypedSection, "samba", translate("Printer Drivers Share [print$]"),
    translate("Windows clients download printer drivers from this share. Required for Point and Print driver deployment."))
s3.addremove = false
s3.anonymous = true

o = s3:option(Value, "print_drivers_path",
    translate("Drivers Directory"),
    translate("Path where Windows printer drivers are stored for client download. Must exist and contain driver files for automatic deployment.")
)
o.placeholder = "/srv/samba/print_drivers"
o.default = "/srv/samba/print_drivers"

o = s3:option(Flag, "print_drivers_browseable",
    translate("Browseable"),
    translate("Whether the drivers share appears in network browse lists. Enable so clients can discover it.")
)
o.default = 1

o = s3:option(Flag, "print_drivers_read_only",
    translate("Read Only"),
    translate("Set to Yes if drivers are pre-installed and should not be modified by clients. Set to No to allow remote driver uploads by admin users.")
)
o.default = 1

o = s3:option(Flag, "print_drivers_guest_ok",
    translate("Allow Guests"),
    translate("Allow guest access to download printer drivers without authentication.")
)
o.default = 0

o = s3:option(Value, "print_drivers_write_list",
    translate("Write List"),
    translate("Users or groups allowed to upload/modify printer drivers remotely. Format: 'root @lpadmin'. Requires Read Only set to No for the listed users to have write access.")
)
o.placeholder = "root @lpadmin"
o:depends("print_drivers_read_only", "0")

-- =================== 文件共享 ===================
local s4 = m:section(TypedSection, "sambashare", translate("Shared Directories"),
    translate("Add directories to share over the network. Each directory refers to a folder on a mounted device."))
s4.anonymous = true
s4.addremove = true

o = s4:option(Value, "name", translate("Share Name"))
o.rmempty = false

o = s4:option(Value, "path", translate("Directory Path"))
o.rmempty = false

o = s4:option(Flag, "browseable", translate("Browseable"))
o.enabled = "yes"
o.disabled = "no"
o.default = "yes"

o = s4:option(Flag, "read_only", translate("Read Only"))
o.enabled = "yes"
o.disabled = "no"
o.default = "no"
o.rmempty = false

o = s4:option(Flag, "force_root", translate("Force Root"))

o = s4:option(Value, "users", translate("Allowed Users"))
o.rmempty = true

o = s4:option(Flag, "guest_ok", translate("Allow Guests"))
o.enabled = "yes"
o.disabled = "no"
o.default = "yes"
o.rmempty = false

o = s4:option(Flag, "guest_only", translate("Guests Only"))
o.enabled = "yes"
o.disabled = "no"
o.default = "no"

o = s4:option(Flag, "inherit_owner", translate("Inherit Owner"))
o.enabled = "yes"
o.disabled = "no"
o.default = "no"

o = s4:option(Value, "create_mask", translate("Create Mask"))
o.maxlength = 4
o.default = "0666"
o.placeholder = "0666"
o.rmempty = false

o = s4:option(Value, "dir_mask", translate("Directory Mask"))
o.maxlength = 4
o.default = "0777"
o.placeholder = "0777"
o.rmempty = false

o = s4:option(Value, "vfs_objects", translate("VFS Objects"))
o.rmempty = true

o = s4:option(Flag, "timemachine", translate("Apple Time Machine Share"))

o = s4:option(Value, "timemachine_maxsize", translate("Time Machine Size (GB)"))
o.rmempty = true
o.maxlength = 5

return m

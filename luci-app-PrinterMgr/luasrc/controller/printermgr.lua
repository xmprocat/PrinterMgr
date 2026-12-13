-- Copyright (C) 2018 dz <dingzhong110@gmail.com>
-- mod by 2021-2022  sirpdboy  <herboy2008@gmail.com> https://github.com/sirpdboy/luci-app-cupsd
-- mod by 2026-  xmprocat  <y6518@live.com> https://github.com/xmprocat/PrinterMgr

module("luci.controller.printermgr", package.seeall)

function index()
	-- if not nixio.fs.access("/etc/config/cupsd") and not nixio.fs.access("/etc/init.d/cupsd") and not nixio.fs.access("/usr/sbin/cupsd") then
	-- 	-- 如果系统既没有 cups 配置也没有 cupsd 二进制，仍然允许加载插件页面（可按需改为 return）
	-- end

	local page = entry({"admin", "services", "printermgr"},
		alias("admin", "services", "printermgr", "status"),
		_("Printer Manager"),
		60)
	page.dependent = true
	page.acl_depends = { "luci-app-PrinterMgr" }

	-- CBI 配置页（用于显示/修改 cupsd 设置）
	entry({"admin", "services", "printermgr", "cupsd-settings"}, cbi("printermgr/cupsd-settings"), _("CUPS Settings"), 10).leaf = true

	-- CBI 配置页（用于显示/修改 cups-pdf 设置）
	entry({"admin", "services", "printermgr", "cups-pdf-settings"}, cbi("printermgr/cups-pdf-settings"), _("PDF Settings"), 20).leaf = true

	-- 设备发现服务配置页
	entry({"admin", "services", "printermgr", "devd-settings"}, call("devd_settings"), _("Device Discovery"), 30).leaf = true
	entry({"admin", "services", "printermgr", "devd-save"}, call("devd_save"))
entry({"admin", "services", "printermgr", "cups-pdf-export"}, call("cups_pdf_export"))

	-- 状态面板（template + ajax）
	entry({"admin", "services", "printermgr", "status"}, template("printermgr_status"), _("Status"), 40).leaf = true

	-- Ajax / rpc endpoints
	entry({"admin", "services", "printermgr_status"}, call("act_status"))
	entry({"admin", "services", "printermgr_enable"}, call("act_enable"))
	entry({"admin", "services", "printermgr_disable"}, call("act_disable"))
end

-- 返回 JSON：cupsd 的安装/运行/init 脚本信息
function act_status()
	local sys  = require "luci.sys"
	local http = require "luci.http"
	local nixio = require "nixio"

	local function has_init(name)
		return nixio.fs.access("/etc/init.d/" .. name)
	end

	local e = { }
	e.cupsd = {
		installed = nixio.fs.access("/etc/config/cupsd") or nixio.fs.access("/usr/sbin/cupsd") or nixio.fs.access("/etc/init.d/cupsd"),
		running   = (sys.call("pidof cupsd > /dev/null") == 0),
		init_name = has_init("cupsd") and "cupsd" or nil
	}
	e.devdserver = {
		installed = nixio.fs.access("/usr/bin/devdserver") or nixio.fs.access("/etc/init.d/devdserver") or nixio.fs.access("/etc/devds_info.json"),
		running   = (sys.call("pidof devdserver > /dev/null") == 0),
		init_name = has_init("devdserver") and "devdserver" or nil
	}

	http.prepare_content("application/json")
	http.write_json(e)
end

-- 启用服务：传入 service=cupsd
function act_enable()
	local http = require "luci.http"
	local sys  = require "luci.sys"
	local nixio = require "nixio"

	local svc = http.formvalue("service") or ""
	local init = nil

	if svc == "cupsd" then
		if nixio.fs.access("/etc/init.d/cupsd") then init = "cupsd" end
	elseif svc == "devdserver" then
		if nixio.fs.access("/etc/init.d/devdserver") then init = "devdserver" end
	end

	local res = { service = svc, ok = false, msg = "" }
	if init then
		local ret = sys.call("/etc/init.d/"..init.." enable >/dev/null 2>&1")
		if ret == 0 then
			-- 可选：同时启动服务（注释掉则只做 enable）
			sys.call("/etc/init.d/"..init.." start >/dev/null 2>&1")
			res.ok = true
		else
			res.msg = "enable failed"
		end
	else
		res.msg = "no init script"
	end

	http.prepare_content("application/json")
	http.write_json(res)
end

-- 禁用服务
function act_disable()
	local http = require "luci.http"
	local sys  = require "luci.sys"
	local nixio = require "nixio"

	local svc = http.formvalue("service") or ""
	local init = nil

	if svc == "cupsd" then
		if nixio.fs.access("/etc/init.d/cupsd") then init = "cupsd" end
	elseif svc == "devdserver" then
		if nixio.fs.access("/etc/init.d/devdserver") then init = "devdserver" end
	end

	local res = { service = svc, ok = false, msg = "" }
	if init then
		local ret = sys.call("/etc/init.d/"..init.." disable >/dev/null 2>&1")
		-- 可选：同时停止服务
		sys.call("/etc/init.d/"..init.." stop >/dev/null 2>&1")
		if ret == 0 then res.ok = true else res.msg = "disable failed" end
	else
		res.msg = "no init script"
	end

	http.prepare_content("application/json")
	http.write_json(res)
end

-- 设备发现服务配置页
function devd_settings()
	local http = require "luci.http"
	local uci = require("luci.model.uci").cursor()
	local sys = require "luci.sys"
	local nixio = require "nixio"
	local fs = require "nixio.fs"

	local ifaces = {}
	pcall(function()
		for entry in nixio.fs.dir("/sys/class/net") do
			local name = tostring(entry):match("([^/]+)$")
			if name and name ~= "lo" then
				ifaces[#ifaces + 1] = name
			end
		end
	end)
	table.sort(ifaces)

	local mcast = uci:get("devdserver", "settings", "mcast_list") or ""

	local effective = fs.readfile("/tmp/devds_info.json") or ""
	local selected = {}
	for token in mcast:gmatch("[^,%s]+") do
		selected[token] = true
	end

	http.prepare_content("text/html")
	luci.template.render("printermgr/devd-settings", {
		devd_ifaces = ifaces,
		devd_selected = selected,
		devd_ka = uci:get("devdserver", "settings", "ka_times") or "3",
		devd_macif = uci:get("devdserver", "settings", "mac_ifname") or "",
		devd_message = nil,
		devd_effective = effective
	})
end

-- 保存设备发现配置
function devd_save()
	local http = require "luci.http"
	local fs = require "nixio.fs"
	local sys = require "luci.sys"
	local uci = require("luci.model.uci").cursor()
	local nixio = require "nixio"

	local mcast = http.formvalue("mcast") or ""
	local ka = http.formvalue("ka_times") or "3"
	local macif = http.formvalue("mac_ifname") or ""

	local valid = {}
	pcall(function()
		for entry in nixio.fs.dir("/sys/class/net") do
			local name = tostring(entry):match("([^/]+)$")
			if name and name ~= "lo" then
				valid[name] = true
			end
		end
	end)

	local picked = {}
	for token in mcast:gmatch("[^,%s]+") do
		if valid[token] then
			picked[#picked + 1] = token
		end
	end
	mcast = table.concat(picked, ",")
	if not ka:match("^%d+$") then
		ka = "3"
	end
	if macif ~= "" and not valid[macif] then
		macif = ""
	end

	uci:set("devdserver", "settings", "mcast_list", mcast)
	uci:set("devdserver", "settings", "ka_times", ka)
	uci:set("devdserver", "settings", "mac_ifname", macif)
	uci:commit("devdserver")

	local hostname = sys.hostname() or "OpenWrt"

	local function esc(v)
		v = tostring(v or "")
		v = v:gsub("\\", "\\\\")
		v = v:gsub('"', '\\"')
		v = v:gsub("\r", "\\r")
		v = v:gsub("\n", "\\n")
		v = v:gsub("\t", "\\t")
		return v
	end

	local services = '"web.port":"80"'
	if sys.call("pidof cupsd > /dev/null") == 0 then
		services = services .. ',\n            "cupsd.port":"631"'
	end

	local json = string.format([=[{
    "%s" :{
        "txtver":"1.0",
        "register.types":"_ydevds._udp.local",
        "base.class":"route",
        "sub.class":"",
        "devices.attr":"",
        "mcast.list":"%s",
        "ucast.list":"",
        "ka.times":"%s",
        "mac.ifname":"%s",
        "services":{
            %s
        }
    }
}
]=], esc(hostname), esc(mcast), esc(ka), esc(macif), services)

	fs.writefile("/etc/devds_info.json", json)
	sys.call("/etc/init.d/devdserver restart >/dev/null 2>&1")
	http.redirect(luci.dispatcher.build_url("admin/services/printermgr/devd-settings"))
end

-- 打包下载 CUPS-PDF 输出目录
function cups_pdf_export()
	local http = require "luci.http"
	local fs = require "nixio.fs"
	local sys = require "luci.sys"

	local dir = "/var/spool/cups-pdf"
	local archive = "/tmp/cups-pdf-export.tar.gz"

	fs.remove(archive)
	if fs.access(dir) then
		sys.call("tar -czf %s -C %s . 2>/dev/null" % {archive, dir})
	end

	if not fs.access(archive) then
		http.status(404, "Not Found")
		http.prepare_content("text/plain")
		http.write("No files available")
		return
	end

	http.header("Content-Type", "application/gzip")
	http.header("Content-Disposition", 'attachment; filename="cups-pdf-files.tar.gz"')

	local f = io.open(archive, "rb")
	if f then
		while true do
			local chunk = f:read(65536)
			if not chunk then break end
			http.write(chunk)
		end
		f:close()
	end
	fs.remove(archive)
end

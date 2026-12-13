-- Device discovery settings: graphical form (UCI) -> /etc/devds_info.json
local fs = require "nixio.fs"
local sys = require "luci.sys"
local nixio = require "nixio"

local m = Map("devdserver", translate("Device Discovery"),
    translate("Configure the mDNS device discovery service. Protocol fields are fixed; only the network parameters below are configurable. Saving regenerates /etc/devds_info.json and restarts devdserver."))

m.on_after_commit = function(self)
    local uci = require "luci.model.uci".cursor()
    local mcast = uci:get("devdserver", "settings", "mcast_list") or ""
    local ka = uci:get("devdserver", "settings", "ka_times") or "3"
    local macif = uci:get("devdserver", "settings", "mac_ifname") or ""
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

    local json = string.format([[{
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
]], esc(hostname), esc(mcast), esc(ka), esc(macif), services)

    fs.writefile("/etc/devds_info.json", json)
    sys.call("/etc/init.d/devdserver restart >/dev/null 2>&1")
end

-- Current network interfaces (exclude loopback); nixio.fs.dir yields names
local ifaces = {}
local seen = {}
pcall(function()
    for entry in nixio.fs.dir("/sys/class/net") do
        local name = tostring(entry):match("([^/]+)$")
        if name and name ~= "lo" and not seen[name] then
            seen[name] = true
            ifaces[#ifaces + 1] = name
        end
    end
end)
table.sort(ifaces)

local s = m:section(TypedSection, "devdserver", translate("Basic Settings"))
s.anonymous = true
s.addremove = false

local o = s:option(MultiValue, "mcast_list",
    translate("Multicast Interfaces"),
    translate("Select the interfaces for mDNS multicast (multiple selection). Leave empty to use all interfaces."))
o.widget = "select"
o.size = 6
o.delimiter = ","
for _, name in ipairs(ifaces) do
    o:value(name, name)
end

o = s:option(Value, "ka_times",
    translate("Keepalive Interval (seconds)"))
o.datatype = "uinteger"
o.default = "3"

o = s:option(ListValue, "mac_ifname",
    translate("MAC Interface"),
    translate("Select the interface used to obtain the MAC address."))
o:value("", translate("Auto"))
for _, name in ipairs(ifaces) do
    o:value(name, name)
end

local d = s:option(DummyValue, "_services", translate("Services"))
d.cfgvalue = function(self, section)
    if sys.call("pidof cupsd > /dev/null") == 0 then
        return "web.port = 80, cupsd.port = 631 (" .. translate("CUPS running") .. ")"
    end
    return "web.port = 80"
end

return m

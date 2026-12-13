-- Device discovery settings: graphical form (UCI) -> /etc/devds_info.json
local fs = require "nixio.fs"
local sys = require "luci.sys"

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

local s = m:section(TypedSection, "devdserver", translate("Basic Settings"))
s.anonymous = true
s.addremove = false

local o = s:option(Value, "mcast_list",
    translate("Multicast Interfaces"),
    translate("Comma-separated interfaces for mDNS multicast, e.g. br-lan. Leave empty to use all interfaces."))
o.placeholder = "br-lan"

o = s:option(Value, "ka_times",
    translate("Keepalive Interval (seconds)"))
o.datatype = "uinteger"
o.default = "3"

o = s:option(Value, "mac_ifname",
    translate("MAC Interface"),
    translate("Interface used to obtain the MAC address, e.g. br-lan. Leave empty to use the default MAC."))
o.placeholder = "br-lan"

local d = s:option(DummyValue, "_services", translate("Services"))
d.cfgvalue = function(self, section)
    if sys.call("pidof cupsd > /dev/null") == 0 then
        return "web.port = 80, cupsd.port = 631 (" .. translate("CUPS running") .. ")"
    end
    return "web.port = 80"
end

return m

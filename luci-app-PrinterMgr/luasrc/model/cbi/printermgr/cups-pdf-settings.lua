-- Copyright (C) 2026  xmprocat  <y6518@live.com> https://github.com/xmprocat/PrinterMgr
-- CUPS-PDF backend configuration (cups-pdf.conf)

local m = Map("cups-pdf", translate("CUPS-PDF Settings"),
    translate("CUPS-PDF is a virtual printer backend that converts print jobs to PDF files via GhostScript."))

m.on_after_commit = function(self)
    luci.sys.call("/usr/sbin/cups-pdf-genconfig 2>/dev/null")
end

-- =================== 路径设置 ===================
local s_path = m:section(TypedSection, "cups-pdf", translate("Path Settings"))
s_path.addremove = false
s_path.anonymous = true

local o = s_path:option(Value, "out",
    translate("Output Directory"),
    translate("Output directory for PDF files. <code>${HOME}</code> expands to the user home, <code>${USER}</code> expands to the username.")
)
o.placeholder = "/var/spool/cups-pdf/${USER}"
o.default = "/var/spool/cups-pdf/${USER}"

o = s_path:option(Value, "anon_dir_name",
    translate("Anonymous Directory"),
    translate("Absolute path for anonymously created PDF files. Ignored if anonymous access is disabled.")
)
o.placeholder = "/var/spool/cups-pdf/ANONYMOUS"
o.default = "/var/spool/cups-pdf/ANONYMOUS"

o = s_path:option(Value, "spool",
    translate("Spool Directory"),
    translate("CUPS-PDF internal spool directory for temporary data during PDF generation.")
)
o.placeholder = "/var/spool/cups-pdf/SPOOL"
o.default = "/var/spool/cups-pdf/SPOOL"

-- =================== 文件命名设置 ===================
local s_name = m:section(TypedSection, "cups-pdf", translate("Filename Settings"))
s_name.addremove = false
s_name.anonymous = true

o = s_name:option(Value, "truncate",
    translate("Truncate Length"),
    translate("Truncate long filenames to this many characters (minimum 8). Affects only the filename, not the full path.")
)
o.datatype = "uinteger"
o.default = 64

o = s_name:option(Value, "cut",
    translate("Cut Extensions"),
    translate("Remove file extensions before appending .pdf. Set to -1 to disable. Recommended: -1 for pure UNIX, 3 for mixed environments.")
)
o.datatype = "integer"
o.default = 3

o = s_name:option(ListValue, "label",
    translate("Job ID Label"),
    translate("Label all jobs with a unique ID to avoid overwriting files with identical names.")
)
o:value("0", translate("Label untitled documents only"))
o:value("1", translate("Label all: prefix 'job_#'"))
o:value("2", translate("Label all: suffix '-job_#'"))
o.default = "0"

o = s_name:option(ListValue, "title_pref",
    translate("Title Source"),
    translate("Where to look first for a title when creating the output filename.")
)
o:value("0", translate("Prefer PS file %Title"))
o:value("1", translate("Prefer commandline title"))
o.default = "0"

-- =================== 用户设置 ===================
local s_user = m:section(TypedSection, "cups-pdf", translate("User Settings"))
s_user.addremove = false
s_user.anonymous = true

o = s_user:option(Value, "anon_user",
    translate("Anonymous User"),
    translate("Username for anonymous PDF creation. Set empty to disable anonymous printing.")
)
o.placeholder = "nobody"
o.default = "nobody"

o = s_user:option(ListValue, "lower_case",
    translate("Lower Case Check"),
    translate("Check user names against lower-case variants (needed for some Windows clients). Can cause mis-identification if user names differ only in case.")
)
o:value("0", translate("Exact match only"))
o:value("1", translate("Check lower case too"))
o.default = "1"

o = s_user:option(Value, "user_prefix",
    translate("User Prefix"),
    translate("Domain prefix prepended to user names in some Active Directory environments.")
)
o.default = ""

o = s_user:option(ListValue, "dir_prefix",
    translate("Include Prefix in Dir"),
    translate("Whether to include the domain prefix in output directory names (if not using <code>${HOME}</code>).")
)
o:value("0", translate("Do not include"))
o:value("1", translate("Include"))
o.default = "0"

o = s_user:option(Value, "remove_prefix",
    translate("Remove Prefix"),
    translate("Strip this prefix from usernames before using in directory paths. Useful for domain-prefixed user names.")
)
o.default = ""

-- =================== 安全设置 ===================
local s_sec = m:section(TypedSection, "cups-pdf", translate("Security Settings"))
s_sec.addremove = false
s_sec.anonymous = true

o = s_sec:option(Value, "anon_umask",
    translate("Anonymous UMASK"),
    translate("umask for anonymous output files. These are INVERSE permissions (0000 = full access).")
)
o.placeholder = "0000"
o.default = "0000"

o = s_sec:option(Value, "user_umask",
    translate("User UMASK"),
    translate("umask for user output files. Default 0077 restricts access to owner only. Changing may introduce security leaks.")
)
o.placeholder = "0077"
o.default = "0077"

o = s_sec:option(Value, "grp",
    translate("Group"),
    translate("System group cups-pdf runs as. Also the GID for created directories and log files.")
)
o.placeholder = "lp"
o.default = "lp"

o = s_sec:option(Flag, "allow_unsafe_options",
    translate("Allow Unsafe Options"),
    translate("Allow users to override any option including those posing SEVERE SECURITY RISKS. Enable only if you fully understand the implications.")
)
o.default = 0

-- =================== 日志设置 ===================
local s_log = m:section(TypedSection, "cups-pdf", translate("Logging Settings"))
s_log.addremove = false
s_log.anonymous = true

o = s_log:option(Value, "log",
    translate("Log Directory"),
    translate("CUPS-PDF log directory. Set empty to disable all logging.")
)
o.placeholder = "/var/log/cups"
o.default = "/var/log/cups"

o = s_log:option(ListValue, "log_type",
    translate("Log Type"),
    translate("Logging verbosity. Combined by adding values: 1=Errors, 2=Status, 4=Debug. Example: 3 = Errors + Status.")
)
o:value("0", translate("Off"))
o:value("1", translate("Errors only"))
o:value("2", translate("Status only"))
o:value("3", translate("Errors + Status"))
o:value("7", translate("Full (Errors+Status+Debug)"))
o.default = "3"

-- =================== PDF 转换设置 ===================
local s_conv = m:section(TypedSection, "cups-pdf", translate("PDF Conversion Settings"))
s_conv.addremove = false
s_conv.anonymous = true

o = s_conv:option(Value, "ghost_script",
    translate("GhostScript Binary"),
    translate("Full path to the GhostScript (gs) binary.")
)
o.placeholder = "/usr/bin/gs"
o.default = "/usr/bin/gs"

o = s_conv:option(Value, "gs_tmp",
    translate("GhostScript Temp Dir"),
    translate("Temporary directory for GhostScript operation. Must be user-writable.")
)
o.placeholder = "/var/tmp"
o.default = "/var/tmp"

o = s_conv:option(Value, "gs_call",
    translate("GhostScript Call"),
    translate("Command line template for calling GhostScript. <code>%s</code> placeholders are: GS binary, PDF version, output file, input file.")
)
o.placeholder = "%s -q -dCompatibilityLevel=%s -dNOPAUSE -dBATCH -dSAFER -sDEVICE=pdfwrite -sOutputFile=\"%s\" -dAutoRotatePages=/PageByPage -dAutoFilterColorImages=false -dColorImageFilter=/FlateEncode -dPDFSETTINGS=/prepress %s"
o.default = "%s -q -dCompatibilityLevel=%s -dNOPAUSE -dBATCH -dSAFER -sDEVICE=pdfwrite -sOutputFile=\"%s\" -dAutoRotatePages=/PageByPage -dAutoFilterColorImages=false -dColorImageFilter=/FlateEncode -dPDFSETTINGS=/prepress %s"

o = s_conv:option(ListValue, "pdf_ver",
    translate("PDF Version"),
    translate("PDF specification version for generated files.")
)
o:value("1.5", "PDF 1.5")
o:value("1.4", "PDF 1.4")
o:value("1.3", "PDF 1.3")
o:value("1.2", "PDF 1.2")
o.default = "1.4"

o = s_conv:option(Value, "post_processing",
    translate("Post-Processing Script"),
    translate("Script called after PDF creation. Passed arguments: PDF filename, username, and raw username. Runs with user privileges. Leave empty for none.")
)
o.default = ""

-- =================== 实验性设置 ===================
local s_exp = m:section(TypedSection, "cups-pdf", translate("Experimental Settings"))
s_exp.addremove = false
s_exp.anonymous = true

o = s_exp:option(Flag, "decode_hex_strings",
    translate("Decode Hex Strings"),
    translate("Try to decode hex strings in document titles for internationalized filenames.")
)
o.default = 0

o = s_exp:option(Flag, "fix_newlines",
    translate("Fix Newlines"),
    translate("Try to fix various unusual line delimiters. Useful for non-Linux-generated files.")
)
o.default = 0

return m

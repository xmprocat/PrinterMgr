#
# HPLIP PostScript filter (hpps) and PPD for HP LaserJet Pro M402/M403
#
# Used by luci-app-PrinterMgr to drive the HP LaserJet Pro M403d
# over CUPS USB printer sharing.
#
# The M402/M403 series is PostScript-capable; hplip ships the official
# PostScript PPD (prnt/ps) which invokes the hpps filter:
#
#   client -> cupsd -> pstops -> hpps -> usb backend -> printer
#
# Only the small hpps filter (plain C, links against libcups) and the
# PPD are packaged; the rest of hplip (Python tools, scan/SANE, hpmud)
# is not needed for printing.
#

include $(TOPDIR)/rules.mk

PKG_NAME:=hplip-printer
PKG_VERSION:=3.26.10
PKG_RELEASE:=1

PKG_SOURCE:=hplip-$(PKG_VERSION).tar.gz
PKG_SOURCE_URL:=@SF/hplip
PKG_HASH:=55ddf24e22d3050bbbfd95ffd797c20f83d6e962bb40157b3e07a35d9e5eec45

PKG_BUILD_DEPENDS:=cups
PKG_LICENSE:=GPL-2.0
PKG_CPE_ID:=cpe:/a:hp:linux_imaging_and_printing_project

# The upstream tarball unpacks into hplip-<version>, not <pkgname>-<version>.
PKG_BUILD_DIR:=$(BUILD_DIR)/hplip-$(PKG_VERSION)

include $(INCLUDE_DIR)/package.mk

define Package/hplip-printer
  SECTION:=utils
  CATEGORY:=Utilities
  SUBMENU:=Printing
  TITLE:=HPLIP hpps filter + HP LaserJet Pro M402/M403 PPD
  URL:=https://developers.hp.com/hp-linux-imaging-and-printing
  DEPENDS:=+libcups-printermgr
endef

define Package/hplip-printer/description
  HPLIP PostScript filter (hpps) and the official PostScript PPD for the
  HP LaserJet Pro M402/M403 series (including the M403d), for use with
  CUPS USB printer sharing.
endef

define Build/Configure
endef

define Build/Compile
	touch $(PKG_BUILD_DIR)/prnt/hpps/config.h
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_CPPFLAGS) -D_GNU_SOURCE \
		-I$(PKG_BUILD_DIR)/prnt/hpps \
		-I$(PKG_BUILD_DIR)/prnt \
		-o $(PKG_BUILD_DIR)/prnt/hpps/hpps \
		$(PKG_BUILD_DIR)/prnt/hpps/hppsfilter.c \
		$(PKG_BUILD_DIR)/prnt/hpps/psbooklet.c \
		$(PKG_BUILD_DIR)/prnt/hpps/psutil.c \
		$(PKG_BUILD_DIR)/prnt/hpps/pserror.c \
		$(PKG_BUILD_DIR)/prnt/hpps/psspec.c \
		$(TARGET_LDFLAGS) -lcups
endef

define Package/hplip-printer/install
	$(INSTALL_DIR) $(1)/usr/lib/cups/filter
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/prnt/hpps/hpps \
		$(1)/usr/lib/cups/filter/hpps
	$(INSTALL_DIR) $(1)/usr/share/cups/model/hplip
	$(INSTALL_DATA) $(PKG_BUILD_DIR)/prnt/ps/hp-laserjet_pro_m402_m403d-ps.ppd.gz \
		$(1)/usr/share/cups/model/hplip/
endef

$(eval $(call BuildPackage,hplip-printer))

#
# Copyright (C) 2026  xmprocat  <y6518@live.com>
# CUPS-PDF virtual printer backend for OpenWrt
# https://www.cups-pdf.de
#
# This is free software, licensed under the GNU General Public License v2.
#

include $(TOPDIR)/rules.mk

PKG_NAME:=cups-pdf
PKG_VERSION:=3.0.3
PKG_RELEASE:=1

PKG_BUILD_DIR:=$(BUILD_DIR)/$(PKG_NAME)-$(PKG_VERSION)
PKG_BUILD_DEPENDS:=cups

include $(INCLUDE_DIR)/package.mk

define Package/cups-pdf
  SECTION:=net
  CATEGORY:=Network
  SUBMENU:=Printing
  DEPENDS:=+cups-printermgr +libcups-printermgr +ghostscript
  TITLE:=CUPS-PDF virtual printer backend
  URL:=https://www.cups-pdf.de
endef

define Package/cups-pdf/description
  CUPS-PDF provides a PDF writer backend for CUPS.
  It converts print jobs to PDF files and places them in
  per-user subdirectories. Supports filename truncation,
  job labeling, anonymous printing, post-processing scripts,
  and various PDF conversion options via GhostScript.
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	cp $(CURDIR)/src/* $(PKG_BUILD_DIR)/
	cp $(CURDIR)/cups-pdf.conf $(PKG_BUILD_DIR)/
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -o $(PKG_BUILD_DIR)/cups-pdf $(PKG_BUILD_DIR)/cups-pdf.c -lcups
endef

define Package/cups-pdf/install
	$(INSTALL_DIR) $(1)/usr/lib/cups/backend
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/cups-pdf $(1)/usr/lib/cups/backend/
	chmod 0700 $(1)/usr/lib/cups/backend/cups-pdf

	$(INSTALL_DIR) $(1)/etc/cups
	$(INSTALL_CONF) $(CURDIR)/cups-pdf.conf $(1)/etc/cups/

	$(INSTALL_DIR) $(1)/usr/share/cups/model
	$(INSTALL_DATA) $(CURDIR)/CUPS-PDF_opt.ppd $(1)/usr/share/cups/model/
	$(INSTALL_DATA) $(CURDIR)/CUPS-PDF_noopt.ppd $(1)/usr/share/cups/model/

	$(INSTALL_DIR) $(1)/usr/sbin
	$(INSTALL_BIN) $(CURDIR)/files/cups-pdf-genconfig $(1)/usr/sbin/

	$(INSTALL_DIR) $(1)/etc/uci-defaults
	$(INSTALL_BIN) $(CURDIR)/files/uci-defaults/cups-pdf $(1)/etc/uci-defaults/cups-pdf
endef

$(eval $(call BuildPackage,cups-pdf))

#
# Standard PostScript fonts for Ghostscript / CUPS-PDF
#
include $(TOPDIR)/rules.mk

PKG_NAME:=ghostscript-fonts-std
PKG_VERSION:=8.11
PKG_RELEASE:=1

PKG_SOURCE:=$(PKG_NAME)-$(PKG_VERSION).tar.gz
PKG_SOURCE_URL:=@SF/gs-fonts
PKG_HASH:=0eb6f356119f2e49b2563210852e17f57f9dcc5755f350a69a46a0d641a0c401

PKG_UNPACK:=gzip -dc $(DL_DIR)/$(PKG_SOURCE) | $(TAR) -C $(PKG_BUILD_DIR) $(TAR_OPTIONS)

include $(INCLUDE_DIR)/package.mk

define Package/ghostscript-fonts-std
  SECTION:=fonts
  CATEGORY:=Utilities
  SUBMENU:=Printing
  TITLE:=Standard PostScript fonts for Ghostscript
  URL:=https://www.ghostscript.com/
  DEPENDS:=+fontconfig
endef

define Package/ghostscript-fonts-std/description
  Standard PostScript fonts (Nimbus, URW) for Ghostscript and CUPS-PDF.
endef

define Build/Configure
endef

define Build/Compile
endef

define Package/ghostscript-fonts-std/install
	$(INSTALL_DIR) $(1)/usr/share/fonts/ghostscript
	$(CP) $(PKG_BUILD_DIR)/fonts $(1)/usr/share/fonts/ghostscript
endef

define Package/ghostscript-fonts-std/postinst
#!/bin/sh
[ -x /usr/bin/fc-cache ] && /usr/bin/fc-cache --force >/dev/null 2>&1
exit 0
endef

$(eval $(call BuildPackage,ghostscript-fonts-std))

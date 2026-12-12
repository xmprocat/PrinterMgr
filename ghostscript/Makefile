#
# Ghostscript for OpenWrt (used by CUPS-PDF)
#
# Aux tools required during the build are compiled with CCAUX (host compiler).
#
include $(TOPDIR)/rules.mk

PKG_NAME:=ghostscript
PKG_VERSION:=10.08.0
PKG_RELEASE:=1

PKG_SOURCE:=$(PKG_NAME)-$(PKG_VERSION).tar.gz
PKG_SOURCE_URL:=https://github.com/ArtifexSoftware/ghostpdl-downloads/releases/download/gs10080
PKG_HASH:=caf199e3f233f1290b27d0972d636f66c303355f2353309b7bfddf1edda06b3d

PKG_INSTALL:=1

include $(INCLUDE_DIR)/package.mk

define Package/ghostscript
  SECTION:=utils
  CATEGORY:=Utilities
  SUBMENU:=Printing
  TITLE:=Ghostscript PostScript/PDF interpreter
  URL:=https://www.ghostscript.com/
  DEPENDS:=+fontconfig +libjpeg-turbo +libpng +zlib +ghostscript-fonts-std
endef

define Package/ghostscript/description
  Ghostscript is an interpreter for the PostScript language and PDF.
  CUPS-PDF uses it to convert print jobs to PDF files.
endef

CONFIGURE_ARGS += \
	--with-drivers=FILES \
	--without-tesseract \
	--without-x \
	--disable-gtk \
	--disable-dbus \
	--disable-cups \
	--disable-openjpeg \
	--without-jbig2dec \
	--without-libtiff \
	--without-ijs \
	--without-libpaper \
	--without-pdftoraster \
	--enable-fontconfig \
	--with-libiconv=no

define Build/Configure
	(cd $(PKG_BUILD_DIR) && $(RM) -r jpeg libpng zlib)
	$(call Build/Configure/Default, , \
		CCAUX="$(HOSTCC)" \
		CFLAGSAUX="$(HOST_CFLAGS)" \
		CPPFLAGSAUX="$(HOST_CPPFLAGS)" \
		LDFLAGSAUX="$(HOST_LDFLAGS)")
endef

define Package/ghostscript/install
	$(INSTALL_DIR) $(1)/usr/bin
	$(INSTALL_BIN) $(PKG_INSTALL_DIR)/usr/bin/* $(1)/usr/bin/
	$(INSTALL_DIR) $(1)/usr/share/ghostscript
	$(CP) $(PKG_INSTALL_DIR)/usr/share/ghostscript/* $(1)/usr/share/ghostscript/
	$(INSTALL_DIR) $(1)/usr/lib
	-$(CP) $(PKG_INSTALL_DIR)/usr/lib/libgs.so* $(1)/usr/lib/
endef

$(eval $(call BuildPackage,ghostscript))

#
# devdserver - mDNS/DNS-SD device discovery service
#
# Sources vendored from https://github.com/xmprocat/devdserver
# (services/devdserver @ 1d5e9491).
#
include $(TOPDIR)/rules.mk

PKG_NAME:=devdserver
PKG_VERSION:=1.0.0
PKG_RELEASE:=1

PKG_BUILD_DIR:=$(BUILD_DIR)/$(PKG_NAME)-$(PKG_VERSION)

include $(INCLUDE_DIR)/package.mk

define Package/devdserver
  SECTION:=utils
  CATEGORY:=Utilities
  SUBMENU:=Printing
  TITLE:=mDNS device discovery service
  URL:=https://github.com/xmprocat/devdserver
  DEPENDS:=+libstdcpp +libpthread
endef

define Package/devdserver/description
  Publishes custom mDNS/DNS-SD services in the LAN. Configuration is
  read from /etc/devds_info.json (profile selected by hostname).
endef

define Package/devdserver/conffiles
/etc/devds_info.json
endef

define Build/Prepare
	mkdir -p $(PKG_BUILD_DIR)
	$(CP) ./src/. $(PKG_BUILD_DIR)/
endef

define Build/Compile
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_CPPFLAGS) \
		-I$(PKG_BUILD_DIR)/service/third_party/cJSON \
		-c $(PKG_BUILD_DIR)/service/third_party/cJSON/cJSON.c \
		-o $(PKG_BUILD_DIR)/cJSON.o
	$(TARGET_CXX) $(TARGET_CXXFLAGS) $(TARGET_CPPFLAGS) -std=c++17 -D_GNU_SOURCE \
		-I$(PKG_BUILD_DIR)/service \
		-I$(PKG_BUILD_DIR)/common/inc \
		-I$(PKG_BUILD_DIR)/common/src \
		-I$(PKG_BUILD_DIR)/service/third_party/cJSON \
		-c $(PKG_BUILD_DIR)/common/src/mdns_wire.cpp \
		-o $(PKG_BUILD_DIR)/mdns_wire.o
	$(TARGET_CXX) $(TARGET_CXXFLAGS) $(TARGET_CPPFLAGS) -std=c++17 -D_GNU_SOURCE \
		-I$(PKG_BUILD_DIR)/service \
		-I$(PKG_BUILD_DIR)/common/inc \
		-I$(PKG_BUILD_DIR)/common/src \
		-I$(PKG_BUILD_DIR)/service/third_party/cJSON \
		-c $(PKG_BUILD_DIR)/common/src/mdns_platform_posix.cpp \
		-o $(PKG_BUILD_DIR)/mdns_platform_posix.o
	$(TARGET_CXX) $(TARGET_CXXFLAGS) $(TARGET_CPPFLAGS) -std=c++17 -D_GNU_SOURCE \
		-I$(PKG_BUILD_DIR)/service \
		-I$(PKG_BUILD_DIR)/common/inc \
		-I$(PKG_BUILD_DIR)/common/src \
		-I$(PKG_BUILD_DIR)/service/third_party/cJSON \
		-c $(PKG_BUILD_DIR)/service/main.cpp \
		-o $(PKG_BUILD_DIR)/main.o
	$(TARGET_CXX) $(TARGET_CXXFLAGS) $(TARGET_CPPFLAGS) -std=c++17 -D_GNU_SOURCE \
		-I$(PKG_BUILD_DIR)/service \
		-I$(PKG_BUILD_DIR)/common/inc \
		-I$(PKG_BUILD_DIR)/common/src \
		-I$(PKG_BUILD_DIR)/service/third_party/cJSON \
		-c $(PKG_BUILD_DIR)/service/config.cpp \
		-o $(PKG_BUILD_DIR)/config.o
	$(TARGET_CXX) $(TARGET_CXXFLAGS) $(TARGET_CPPFLAGS) -std=c++17 -D_GNU_SOURCE \
		-I$(PKG_BUILD_DIR)/service \
		-I$(PKG_BUILD_DIR)/common/inc \
		-I$(PKG_BUILD_DIR)/common/src \
		-I$(PKG_BUILD_DIR)/service/third_party/cJSON \
		-c $(PKG_BUILD_DIR)/service/mdns_responder.cpp \
		-o $(PKG_BUILD_DIR)/mdns_responder.o
	$(TARGET_CXX) $(TARGET_LDFLAGS) -static-libstdc++ -static-libgcc -o $(PKG_BUILD_DIR)/devdserver \
		$(PKG_BUILD_DIR)/cJSON.o \
		$(PKG_BUILD_DIR)/mdns_wire.o \
		$(PKG_BUILD_DIR)/mdns_platform_posix.o \
		$(PKG_BUILD_DIR)/main.o \
		$(PKG_BUILD_DIR)/config.o \
		$(PKG_BUILD_DIR)/mdns_responder.o \
		-lpthread -lgcc_eh
endef

define Package/devdserver/install
	$(INSTALL_DIR) $(1)/usr/bin
	$(INSTALL_BIN) $(PKG_BUILD_DIR)/devdserver $(1)/usr/bin/
	$(INSTALL_DIR) $(1)/etc
	$(INSTALL_CONF) ./files/devds_info.json $(1)/etc/devds_info.json
	$(INSTALL_DIR) $(1)/etc/init.d
	$(INSTALL_BIN) ./files/devdserver.init $(1)/etc/init.d/devdserver

	$(INSTALL_DIR) $(1)/etc/uci-defaults
	$(INSTALL_BIN) ./files/uci-defaults/devdserver $(1)/etc/uci-defaults/devdserver
endef

$(eval $(call BuildPackage,devdserver))

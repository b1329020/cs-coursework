CXX ?= g++
PKG_CONFIG ?= pkg-config
CXXFLAGS ?= -O2 -Wall -Wextra -Wpedantic
SOURCES = sync_client.cpp sftp_client.cpp file_events.cpp

ifeq ($(OS),Windows_NT)
  TARGET = sync_client.exe
  SSH_LIBS = $(shell $(PKG_CONFIG) --static --libs libssh2) -lcrypt32 -lbcrypt -luser32 -ladvapi32
  PLATFORM_FLAGS = -static
else
  TARGET = sync_client
  SSH_LIBS = $(shell $(PKG_CONFIG) --libs libssh2)
  PLATFORM_FLAGS = -pthread
endif

.PHONY: all check-library server clean
all: $(TARGET)

check-library:
	@$(PKG_CONFIG) --atleast-version=1.11.1 libssh2 || { echo "Install libssh2 development files (1.11.1 or later)."; exit 1; }

$(TARGET): $(SOURCES) sftp_client.hpp file_events.hpp linux_tree_watch.hpp | check-library
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 $(PLATFORM_FLAGS) $(shell $(PKG_CONFIG) --cflags libssh2) $(SOURCES) $(LDFLAGS) $(SSH_LIBS) $(LDLIBS) -o $@

server: sftp-directory-watch

sftp-directory-watch: sync_watch_linux.cpp linux_tree_watch.hpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 sync_watch_linux.cpp $(LDFLAGS) -o $@

clean:
	rm -f $(TARGET) sftp-directory-watch

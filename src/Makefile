include scriptloader/makefile.inc
include mysql/makefile.inc

CXX := g++
CXXFLAGS := -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wnon-virtual-dtor -g -I/usr/include/mysql
EFLAGS := $(SCRIPTLOADER-EFLAGS) $(SQLSCHEMA-EFLAGS)
LDFLAGS := -pthread

CPP_SOURCES := \
	main.cpp \
	protocols/rfc_6455/RFC_6455.cpp \
	protocols/rfc_6455/sha1/sha1.cpp \
	protocols/rfc_6455/base64/base64.cpp \
	Connection.cpp \
	ConnectionsWaiting.cpp \
	ChannelRegistry.cpp \
	ChannelSelector.cpp \
	Console.cpp \
	ListenerClass.cpp \
	common/SocketClass.cpp \
	common/TCPClient.cpp \
	common/TCPListener.cpp \
	common/EpollPoller.cpp \
	common/Logger.cpp

CC_SOURCES := Channel.cc

OBJECTS := $(CPP_SOURCES:.cpp=.o) $(CC_SOURCES:.cc=.o)
EXECUTABLE := Scribble
SCRIPTLOADER_PATH := $(SCRIPTLOADER:%=scriptloader/%)
SQLSCHEMA_PATH := $(SQLSCHEMA:%=mysql/%)

.PHONY: all clean subdirs unit

all: subdirs $(EXECUTABLE)

subdirs:
	$(MAKE) -C scriptloader
	$(MAKE) -C mysql

clean:
	rm -f $(OBJECTS) $(EXECUTABLE) unit_server.o unit_server
	$(MAKE) clean -C scriptloader
	$(MAKE) clean -C mysql
	$(MAKE) clean -C protocols/rfc_6455

$(EXECUTABLE): $(OBJECTS) subdirs
	$(CXX) $(LDFLAGS) $(OBJECTS) $(SCRIPTLOADER_PATH) $(SQLSCHEMA_PATH) -o $@ $(EFLAGS)

unit: subdirs
	$(MAKE) unit -C protocols/rfc_6455
	$(MAKE) unit -C scriptloader
	$(MAKE) unit -C mysql

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

%.o: %.cc
	$(CXX) $(CXXFLAGS) -c $< -o $@

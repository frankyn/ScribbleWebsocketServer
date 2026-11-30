include scriptloader/makefile.inc
include mysql/makefile.inc

CXX := g++
CLANG_TIDY := clang-tidy
CXXFLAGS := -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wnon-virtual-dtor -g -I/usr/include/mysql
EFLAGS := $(SCRIPTLOADER-EFLAGS) $(SQLSCHEMA-EFLAGS)
LDFLAGS := -pthread

LIB_CPP_SOURCES := \
	protocols/rfc_6455/RFC_6455.cpp \
	protocols/rfc_6455/sha1/sha1.cpp \
	protocols/rfc_6455/base64/base64.cpp \
	Connection.cpp \
	ConnectionsWaiting.cpp \
	ChannelRegistry.cpp \
	ChannelSynchronizer.cpp \
	ChannelSelector.cpp \
	Console.cpp \
	ListenerClass.cpp \
	common/SocketClass.cpp \
	common/TCPClient.cpp \
	common/TCPListener.cpp \
	common/EpollPoller.cpp \
	common/Logger.cpp

CC_SOURCES := Channel.cc

LIB_OBJECTS := $(LIB_CPP_SOURCES:.cpp=.o) $(CC_SOURCES:.cc=.o)
MAIN_OBJECT := main.o
UNIT_SERVER_OBJECT := unit_server.o
EXECUTABLE := Scribble
SCRIPTLOADER_PATH := $(SCRIPTLOADER:%=scriptloader/%)
SQLSCHEMA_PATH := $(SQLSCHEMA:%=mysql/%)

TIDY_FILES := \
	main.cpp \
	unit_server.cpp \
	$(LIB_CPP_SOURCES) \
	$(CC_SOURCES) \
	scriptloader/ScriptLoader.cc \
	scriptloader/unit_scriptloader.cc \
	mysql/MySQL.cpp \
	mysql/unit_mysql.cpp \
	protocols/rfc_6455/unit_protocol.cpp

.PHONY: all clean subdirs unit tidy

all: subdirs $(EXECUTABLE)

subdirs:
	$(MAKE) -C scriptloader
	$(MAKE) -C mysql

clean:
	rm -f $(LIB_OBJECTS) $(MAIN_OBJECT) $(UNIT_SERVER_OBJECT) $(EXECUTABLE) unit_server
	$(MAKE) clean -C scriptloader
	$(MAKE) clean -C mysql
	$(MAKE) clean -C protocols/rfc_6455

$(EXECUTABLE): $(MAIN_OBJECT) $(LIB_OBJECTS) subdirs
	$(CXX) $(LDFLAGS) $(MAIN_OBJECT) $(LIB_OBJECTS) $(SCRIPTLOADER_PATH) $(SQLSCHEMA_PATH) -o $@ $(EFLAGS)

unit_server: $(UNIT_SERVER_OBJECT) $(LIB_OBJECTS) subdirs
	$(CXX) $(LDFLAGS) $(UNIT_SERVER_OBJECT) $(LIB_OBJECTS) $(SCRIPTLOADER_PATH) $(SQLSCHEMA_PATH) -o $@ $(EFLAGS)

unit: subdirs unit_server
	$(MAKE) unit -C protocols/rfc_6455
	$(MAKE) unit -C scriptloader
	$(MAKE) unit -C mysql

tidy:
	$(CLANG_TIDY) $(TIDY_FILES) -- -std=c++20 -I. -I/usr/include/mysql

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

%.o: %.cc
	$(CXX) $(CXXFLAGS) -c $< -o $@

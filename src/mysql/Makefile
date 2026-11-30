include makefile.inc

CXX := g++
CXXFLAGS := -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wnon-virtual-dtor -g -I/usr/include/mysql
LDFLAGS := -pthread
LDLIBS := $(SQLSCHEMA-EFLAGS)

SRCS := MySQL.cpp
UNITSRCS := unit_mysql.cpp
OBJS := $(SRCS:.cpp=.o)
UNITOBJS := $(UNITSRCS:.cpp=.o) ../common/Logger.o
EXECUTABLE := unit_mysql

.PHONY: all unit clean

all: $(OBJS)

unit: $(EXECUTABLE)

clean:
	rm -f $(OBJS) $(UNITSRCS:.cpp=.o) $(EXECUTABLE)

$(EXECUTABLE): $(OBJS) $(UNITOBJS)
	$(CXX) $(LDFLAGS) $(OBJS) $(UNITOBJS) -o $@ $(LDLIBS)

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

../common/Logger.o: ../common/Logger.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

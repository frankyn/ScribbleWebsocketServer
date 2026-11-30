include makefile.inc

CXX := g++
CXXFLAGS := -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wnon-virtual-dtor -g
LDFLAGS := -pthread
LDLIBS := $(SCRIPTLOADER-EFLAGS)

SRCS := ScriptLoader.cc
UNITSRCS := unit_scriptloader.cc
OBJS := $(SRCS:.cc=.o)
UNITOBJS := $(UNITSRCS:.cc=.o) ../common/Logger.o
EXECUTABLE := unit_scriptloader

.PHONY: all unit clean

all: $(OBJS)

unit: $(EXECUTABLE)

clean:
	rm -f $(OBJS) $(UNITSRCS:.cc=.o) $(EXECUTABLE)

$(EXECUTABLE): $(OBJS) $(UNITOBJS)
	$(CXX) $(LDFLAGS) $(OBJS) $(UNITOBJS) -o $@ $(LDLIBS)

%.o: %.cc
	$(CXX) $(CXXFLAGS) -c $< -o $@

../common/Logger.o: ../common/Logger.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

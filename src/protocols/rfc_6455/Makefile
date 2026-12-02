CXX := g++
CXXFLAGS := -std=c++20 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wnon-virtual-dtor -g
LDFLAGS := -pthread

SRCS := RFC_6455.cpp base64/base64.cpp sha1/sha1.cpp
UNITSRCS := unit_protocol.cpp
OBJS := $(SRCS:.cpp=.o)
UNITOBJS := $(UNITSRCS:.cpp=.o)
EXECUTABLE := RFC_6455_Unit_Test

.PHONY: all unit clean

all: $(OBJS)

unit: $(EXECUTABLE)

clean:
	rm -f $(OBJS) $(UNITOBJS) $(EXECUTABLE)

$(EXECUTABLE): $(OBJS) $(UNITOBJS)
	$(CXX) $(LDFLAGS) $(OBJS) $(UNITOBJS) -o $@

%.o: %.cpp
	$(CXX) $(CXXFLAGS) -c $< -o $@

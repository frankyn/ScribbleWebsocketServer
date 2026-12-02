CC=g++
WARNINGS=-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wconversion -Wsign-conversion
CFLAGS=-c $(WARNINGS) -std=c++20 -pthread
LDFLAGS= -pthread
UNITSOURCES =  unit_protocol.cpp  
SOURCES= RFC_6455.h RFC_6455.cpp base64/base64.h base64/base64.cpp sha1/sha1.h sha1/sha1.cpp ../WSProtocol.h
OBJECTS = $(SOURCES:.cpp=.o)
UNITOBJECTS = $(UNITSOURCES:.cpp=.o)
EXECUTABLE= RFC_6455_Unit_Test

# The vendored SHA-1 and base64 code is kept as published; only its
# narrowing conversions are exempt from the warnings above.
sha1/sha1.o base64/base64.o: WARNINGS += -Wno-conversion -Wno-sign-conversion

all: $(SOURCES) $(OBJECTS)

unit: $(SOURCES) $(UNITSOURCES) $(EXECUTABLE)

clean:
	  rm *.o

$(EXECUTABLE): $(OBJECTS) $(UNITOBJECTS)
	$(CC) $(LDFLAGS) $(OBJECTS) $(UNITOBJECTS) -o $@

.cpp.o:
	$(CC) $(CFLAGS) $< -o $@


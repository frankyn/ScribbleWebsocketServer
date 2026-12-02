include makefile.inc
CC=g++
CFLAGS=-c -Wall -std=c++20 -pthread
EFLAGS= $(SCRIPTLOADER-EFLAGS)
LDFLAGS= -pthread
UNITSOURCES= unit_scriptloader.cc ../common/Logger.h ../common/Logger.cpp
SOURCES= ScriptLoader.h ScriptLoader.cc
OBJECTS = $(SOURCES:.cc=.o)
UNITOBJECTS = $(UNITSOURCES:.cc=.o)
EXECUTABLE= unit_scriptloader

all: $(SOURCES) $(OBJECTS)

unit: $(SOURCES) $(UNITSOURCES) $(EXECUTABLE)

clean:
	rm *.o

$(EXECUTABLE): $(OBJECTS) $(UNITOBJECTS)
	$(CC) $(LDFLAGS) $(OBJECTS) $(UNITOBJECTS) -o $@ $(EFLAGS)

.cpp.o:
	$(CC) $(CFLAGS) $< -o $@


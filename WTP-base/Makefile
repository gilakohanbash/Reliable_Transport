# Compiler and flags
CXX = g++
CXXFLAGS = -Wall -O2

# Target binaries
TARGETS = wSender wReceiver

# Source files
SENDER_SRC = wSender.cpp
RECEIVER_SRC = wReceiver.cpp

# Object files
SENDER_OBJ = $(SENDER_SRC:.cpp=.o)
RECEIVER_OBJ = $(RECEIVER_SRC:.cpp=.o)

# Default target to build all executables
all: $(TARGETS)

# Build wSender
wSender: $(SENDER_OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $(SENDER_OBJ)

# Build wReceiver
wReceiver: $(RECEIVER_OBJ)
	$(CXX) $(CXXFLAGS) -o $@ $(RECEIVER_OBJ)

# Clean up build artifacts
clean:
	rm -f $(TARGETS) $(SENDER_OBJ) $(RECEIVER_OBJ)

# Dependencies with paths to header files in starter_files directory
wSender.o: wSender.cpp ../starter_files/PacketHeader.h ../starter_files/crc32.h
wReceiver.o: wReceiver.cpp ../starter_files/PacketHeader.h ../starter_files/crc32.h

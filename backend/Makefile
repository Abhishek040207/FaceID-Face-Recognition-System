# ─────────────────────────────────────────────────────────────────────────────
#  FaceID — Makefile for the C++ backend server
#  Run `make` inside the backend/ folder to compile.
#  Run `make clean` to remove the compiled binary.
# ─────────────────────────────────────────────────────────────────────────────

CXX      = g++
TARGET   = server
SOURCE   = server.cpp

# pkg-config automatically provides the correct -I and -L flags for OpenCV
CXXFLAGS = -std=c++17 -O2 -Wall $(shell pkg-config --cflags opencv4)
LIBS     = $(shell pkg-config --libs opencv4) -lpthread

all: $(TARGET)

$(TARGET): $(SOURCE)
	$(CXX) $(CXXFLAGS) $(SOURCE) -o $(TARGET) $(LIBS)
	@echo "✔  Compiled successfully → ./$(TARGET)"
	@echo "   Run with: ./server"

clean:
	rm -f $(TARGET)
	@echo "Cleaned up."

.PHONY: all clean

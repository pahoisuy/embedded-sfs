# Đường dẫn tới thư mục cài SystemC (chứa include/ và lib/ hoặc lib-linux64/)
SYSTEMC_HOME ?= /usr/local/systemc
SC_LIBDIR    ?= $(firstword $(wildcard $(SYSTEMC_HOME)/lib-linux64 $(SYSTEMC_HOME)/lib64 $(SYSTEMC_HOME)/lib))

CC       ?= gcc
CXX      ?= g++
CFLAGS   ?= -std=c11 -O2 -g -Wall -Wextra
CXXFLAGS ?= -std=c++17 -O2 -g -Wall -Wextra
CPPFLAGS += -I$(SYSTEMC_HOME)/include
LDFLAGS  += -L$(SC_LIBDIR) -Wl,-rpath,$(SC_LIBDIR)
LDLIBS   += -lsystemc -lm -lpthread

TARGET = sfs_sim
CXXSRCS = main.cpp host.cpp fs_controller.cpp
OBJS = $(CXXSRCS:.cpp=.o) sfs.o
HDRS = interfaces.h host.h fs_controller.h block_device.h ../sfs.h ../blockdev.h

$(TARGET): $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

%.o: %.cpp $(HDRS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<

sfs.o: ../sfs.c ../sfs.h ../blockdev.h
	$(CC) $(CFLAGS) -c -o $@ $<

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET) *.o sfs_wave.vcd

.PHONY: run clean

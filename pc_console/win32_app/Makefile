# DAQ Viewer (C thuần + Win32 + GDI + SQLite amalgamation)
# Build: mingw32-make   (MinGW-w64 gcc, ví dụ C:\Strawberry\c\bin trong PATH)
# Kết quả: build/daq_viewer.exe. Build lại từ đầu: xóa thư mục build.

CC      := gcc
WINDRES := windres
COMMON  := ../../common
SQLITE  := third_party/sqlite
OUT     := build
TARGET  := $(OUT)/daq_viewer.exe

CFLAGS  := -std=gnu11 -O2 -Wall -Wextra -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 \
           -Isrc -I$(COMMON)/protocol -I$(SQLITE) -MMD -MP
LDFLAGS := -municode -mwindows -static
LIBS    := -lcomctl32 -lcomdlg32 -lgdi32 -ladvapi32

vpath %.c src $(COMMON)/protocol
OBJS := $(addprefix $(OUT)/,main.o chart.o source.o db.o protocol.o crc8.o sqlite3.o app_res.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) -o $@ $^ $(LDFLAGS) $(LIBS)

$(OUT)/%.o: %.c | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/sqlite3.o: $(SQLITE)/sqlite3.c | $(OUT)
	$(CC) -O2 -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DQS=0 -c $< -o $@

$(OUT)/app_res.o: app.rc app.manifest | $(OUT)
	$(WINDRES) app.rc -O coff -o $@

$(OUT):
	mkdir $(OUT)

.PHONY: all
-include $(OBJS:.o=.d)

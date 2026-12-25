CC      ?= cc
CFLAGS  ?= -O2 -std=c11 -Wall -Wextra -Wpedantic -Werror
CPPFLAGS = -Iinclude
LDFLAGS  = -lm

TARGET   = pa28perf
OBJS     = src/main.o src/pa28_isa.o src/pa28_climb.o src/pa28_cruise.o

.PHONY: all clean test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS) $(LDFLAGS)

src/main.o: src/main.c include/pa28.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -c src/main.c -o src/main.o

src/pa28_isa.o: src/pa28_isa.c include/pa28.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -c src/pa28_isa.c -o src/pa28_isa.o

src/pa28_climb.o: src/pa28_climb.c include/pa28.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -c src/pa28_climb.c -o src/pa28_climb.o

src/pa28_cruise.o: src/pa28_cruise.c include/pa28.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -c src/pa28_cruise.c -o src/pa28_cruise.o

test: $(TARGET)
	./$(TARGET) roc --alt 0 --isa 0
	./$(TARGET) climb --start-alt 0 --end-alt 4000 --isa 0
	./$(TARGET) cruise --alt 4000 --isa 0 --power 65 --mix power
	./$(TARGET) cruise --alt 2000 --isa 0 --power 100 --mix power
	./$(TARGET) rpm --alt 4000 --isa 0 --power 65
	./$(TARGET) range --alt 4000 --isa 0 --power 65 --mix economy --json

clean:
	rm -f $(OBJS) $(TARGET)

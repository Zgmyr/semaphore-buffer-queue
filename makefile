CC = g++
CFLAGS = -Wall

TARGET = buffer

$(TARGET): producerConsumer.o
	$(CC) $(CFLAGS) -o $@ $^

%.o: %.cpp
	$(CC) $(CFLAGS) -c $^

.PHONY: clean

clean:
	/bin/rm -rf *.o $(TARGET)

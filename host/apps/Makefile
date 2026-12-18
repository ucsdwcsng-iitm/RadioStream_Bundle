# make [SOURCE=source_file] [SINK=sink_file]
# SOURCE (DL): source_file, source_tone, my_source.   SINK (UL): sink_file, sink_count, sink_udp, my_sink.   Your own file names work the same way.
# The number of channels comes from stream.cfg when the programs start.
SOURCE ?= source_file
SINK   ?= sink_file
CFLAGS ?= -O3 -Wall -Wextra

all: producer consumer rs_status
producer: FORCE
	$(CC) $(CFLAGS) -DRUNTIME_CONFIG producer.c $(SOURCE).c rs_client.c -o $@ -lrt -lm
consumer: FORCE
	$(CC) $(CFLAGS) -DRUNTIME_CONFIG consumer.c $(SINK).c rs_client.c -o $@ -lrt -lm
rs_status: FORCE
	$(CC) $(CFLAGS) rs_status.c -o $@ -lrt
producer_tone: FORCE
	$(CC) $(CFLAGS) -DRUNTIME_CONFIG producer.c source_tone.c rs_client.c -o $@ -lrt -lm
clean:
	rm -f producer consumer rs_status producer_tone
FORCE:
.PHONY: all clean FORCE

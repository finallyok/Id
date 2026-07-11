CC      = gcc
CFLAGS  = -std=c11 -Wall -Wextra -pthread
LDFLAGS = -pthread

SRCS    = pidLib.c spinlock_stub.c idHashLookup.c epoch_rcu.c
OBJS    = $(SRCS:.c=.o)

TEST_DIR   = tests
TEST_SRCS  = $(TEST_DIR)/test_init.c \
             $(TEST_DIR)/test_alloc.c \
             $(TEST_DIR)/test_free.c \
             $(TEST_DIR)/test_wraparound.c \
             $(TEST_DIR)/test_exhaustion.c \
             $(TEST_DIR)/test_concurrent.c \
             $(TEST_DIR)/test_interleaved.c \
             $(TEST_DIR)/test_properties.c \
             $(TEST_DIR)/test_hash_init.c \
             $(TEST_DIR)/test_hash_ops.c \
             $(TEST_DIR)/test_hash_properties.c \
             $(TEST_DIR)/test_hash_concurrent.c

TEST_BINS  = $(TEST_SRCS:.c=)

.PHONY: all clean tests

all: $(OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

# Build each test binary linking against the library sources
$(TEST_DIR)/%: $(TEST_DIR)/%.c $(SRCS)
	$(CC) $(CFLAGS) -o $@ $< $(SRCS) $(LDFLAGS)

tests: $(TEST_BINS)

clean:
	rm -f $(OBJS) $(TEST_BINS)

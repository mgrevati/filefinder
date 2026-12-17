CC      := gcc
CFLAGS  := -std=c11 -Wall -Wextra -O2 -Iinclude
LDFLAGS := -lsqlite3 -lcrypto -lmicrohttpd -lm

ifeq ($(OS),Windows_NT)
  EXE_EXT := .exe
  LDFLAGS += -lws2_32
  MKDIR_P = powershell -NoProfile -Command "New-Item -ItemType Directory -Force -Path '$(1)' | Out-Null"
  RM_RF   = powershell -NoProfile -Command "Remove-Item -Recurse -Force -ErrorAction SilentlyContinue '$(1)'"
else
  EXE_EXT :=
  MKDIR_P = mkdir -p $(1)
  RM_RF   = rm -rf $(1)
endif

BUILD_DIR := build
BIN_DIR   := bin
TARGET    := $(BIN_DIR)/filemind_server$(EXE_EXT)
TEST_BIN  := $(BIN_DIR)/filemind_tests$(EXE_EXT)

CORE_SRCS := \
	src/database/database.c \
	src/models/file_model.c \
	src/datastructures/dsa_array.c \
	src/datastructures/dsa_list.c \
	src/datastructures/dsa_stack.c \
	src/datastructures/dsa_queue.c \
	src/datastructures/dsa_hashtable.c \
	src/datastructures/dsa_trie.c \
	src/datastructures/dsa_avl.c \
	src/datastructures/dsa_heap.c \
	src/datastructures/dsa_graph.c \
	src/services/categorisation.c \
	src/services/hashing.c \
	src/services/scanner.c \
	src/services/search.c \
	src/services/content_search.c \
	src/services/relationships.c \
	src/services/recovery.c \
	src/services/storage.c \
	src/services/history.c \
	src/services/priority.c \
	src/services/missing.c \
	src/services/project_bundle.c \
	src/services/organiser.c \
	src/services/operations.c \
	src/services/recycle_bin.c \
	src/services/cleanup.c \
	src/controllers/file_controller.c \
	src/controllers/intelligence_controller.c \
	src/controllers/operations_controller.c \
	src/routes/api_router.c \
	src/utils/utils.c \
	src/utils/platform.c \
	src/utils/json_utils.c

SERVER_SRCS := src/main.c src/routes/api_server.c
TEST_SRCS   := tests/test_runner.c

CORE_OBJS   := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(CORE_SRCS))
SERVER_OBJS := $(patsubst src/%.c,$(BUILD_DIR)/%.o,$(SERVER_SRCS))
TEST_OBJS   := $(patsubst tests/%.c,$(BUILD_DIR)/tests/%.o,$(TEST_SRCS))

.PHONY: all test init-db run clean

all: $(TARGET)

$(TARGET): $(CORE_OBJS) $(SERVER_OBJS)
	@$(call MKDIR_P,$(BIN_DIR))
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

$(TEST_BIN): $(CORE_OBJS) $(TEST_OBJS)
	@$(call MKDIR_P,$(BIN_DIR))
	$(CC) $(CFLAGS) $^ -o $@ -lsqlite3 -lcrypto -lm

$(BUILD_DIR)/%.o: src/%.c
	@$(call MKDIR_P,$(dir $@))
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/tests/%.o: tests/%.c
	@$(call MKDIR_P,$(dir $@))
	$(CC) $(CFLAGS) -c $< -o $@

test: $(TEST_BIN)
	./$(TEST_BIN)

init-db:
	sqlite3 database/filemind.db < database/schema.sql

run: $(TARGET)
	@$(call MKDIR_P,logs)
	./$(TARGET) --port 8080 --db database/filemind.db --schema database/schema.sql --trash .filemind_trash

clean:
	@$(call RM_RF,$(BUILD_DIR))
	@$(call RM_RF,$(BIN_DIR))
	@$(call RM_RF,tests/tmp_workspace)

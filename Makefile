CC ?= gcc
BISON ?= bison
FLEX ?= flex
CFLAGS ?= -Wall -Wextra -std=gnu11

PARSER_C = src/parser.tab.c
PARSER_H = src/parser.tab.h
LEXER_C = src/lex.yy.c
TARGET = compiler

.PHONY: all clean test

all: $(TARGET)

$(PARSER_C) $(PARSER_H) &: src/parser.y
	$(BISON) -d -o $(PARSER_C) src/parser.y

$(LEXER_C): src/lexer.l $(PARSER_H)
	$(FLEX) -o $(LEXER_C) src/lexer.l

$(TARGET): $(PARSER_C) $(LEXER_C) src/compiler.c src/compiler.h src/types.c src/types.h
	$(CC) $(CFLAGS) -o $(TARGET) $(PARSER_C) $(LEXER_C) src/compiler.c src/types.c

infrastructure_test: tests/phase2/infrastructure.c src/compiler.c src/compiler.h
	$(CC) $(CFLAGS) -Isrc -o $@ tests/phase2/infrastructure.c src/compiler.c

types_test: tests/phase2/types.c src/types.c src/types.h src/compiler.c src/compiler.h
	$(CC) $(CFLAGS) -Isrc -o $@ tests/phase2/types.c src/types.c src/compiler.c

test: $(TARGET) infrastructure_test types_test
	./infrastructure_test
	./types_test 2>/dev/null
	@set -eu; report=$$(./$(TARGET) tests/phase2/recovery.txt 2>&1 || test $$? -eq 1); \
	for pattern in "line 1: syntax error" "line 3: syntax error" "line 4: syntax error" "Syntax errors: 3"; do \
		echo "$$report" | grep -F "$$pattern"; \
	done
	@set -eu; \
	for file in tests/valid/*.txt; do \
		if ./$(TARGET) < "$$file"; then echo "PASS (valid): $$file"; \
		else echo "FAIL (valid): $$file"; exit 1; fi; \
	done; \
	for file in tests/invalid/*.txt; do \
		if ./$(TARGET) < "$$file"; then echo "FAIL (invalid): $$file"; exit 1; \
		else test $$? -eq 1; echo "PASS (invalid): $$file"; fi; \
	done

clean:
	rm -f $(PARSER_C) $(PARSER_H) $(LEXER_C) $(TARGET) infrastructure_test types_test
